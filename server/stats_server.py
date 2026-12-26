#!/usr/bin/env python3
"""Приём обезличенной статистики HeatControl и закрытый просмотр статистики.

Только стандартная библиотека Python 3 (проверено на 3.12). Запуск:
  python3 stats_server.py --data-dir /data --port 18081

Приём отчётов:
  POST /api/stats  {"installation_id":"123456789012","version":"0.4.46",
                    "build":24,"signature":"<hex hmac-sha256>"}
  Подпись — HMAC-SHA256 общим секретом приложения от строки
  "HCSTAT1|<installation_id>|<version>|<build>" (hex в нижнем регистре).
  Секрет сервера — файл <data>/hmac.key (64 hex-символа = 32 байта).

Доступ администратора (логин/пароль внутри сервиса, без Basic Auth в Caddy):
  GET  /stats              — вход/статистика
  GET  /stats/setup        — первичная настройка по одноразовому коду
  GET  /stats/account      — смена логина/пароля, выход
  POST /stats/login, /stats/setup, /stats/account, /stats/logout

Файлы управления в <data>/admin (отдельная SMB-шара HeatControlStats):
  setup-code.txt — одноразовый код первичной настройки (создаёт сервис);
  reset-admin    — пустой файл, созданный пользователем: сервис удаляет
                   администратора и сессии и выдаёт новый setup-code.txt.
"""
from __future__ import annotations

import argparse
import hashlib
import hmac
import html
import json
import os
import re
import secrets
import sqlite3
import sys
import threading
import time
from contextlib import contextmanager
from datetime import datetime, timedelta, timezone
from http.cookies import CookieError, SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

YEKT = timezone(timedelta(hours=5))
VERSION_RE = re.compile(r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$")
INSTALL_RE = re.compile(r"^[0-9]{12}$")
SIGNATURE_RE = re.compile(r"^[0-9a-f]{64}$")
HEX_KEY_RE = re.compile(r"^[0-9a-fA-F]{64}$")

MAX_BODY = 1024            # лимит JSON /api/stats, байт
MAX_FORM_BODY = 16 * 1024  # лимит HTML-форм, байт

PBKDF2_ITERATIONS = 600_000
SESSION_TTL = 12 * 3600
SESSION_COOKIE = "hc_stats_session"
SETUP_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"  # без 0/O/1/I
SETUP_GROUPS = 3
SETUP_GROUP_LEN = 4
SETUP_CODE_LEN = SETUP_GROUPS * SETUP_GROUP_LEN

DATA_DIR: Path = Path("/data")
HMAC_KEY: bytes = b""
_STOP_EVENT = threading.Event()
_ADMIN_LOCK = threading.RLock()

CSP = ("default-src 'none'; style-src 'unsafe-inline'; "
       "form-action 'self'; frame-ancestors 'none'; base-uri 'none'")


# --------------------------------------------------------------------------
#  Пути и база данных
# --------------------------------------------------------------------------

def admin_dir() -> Path:
    return DATA_DIR / "admin"


def db_path() -> Path:
    return DATA_DIR / "stats.sqlite3"


@contextmanager
def db():
    """Отдельное соединение на операцию: сервис многопоточный."""
    conn = sqlite3.connect(str(db_path()), timeout=10)
    conn.row_factory = sqlite3.Row
    try:
        conn.execute("PRAGMA busy_timeout=10000")
        yield conn
        conn.commit()
    except BaseException:
        conn.rollback()
        raise
    finally:
        conn.close()


def init_db() -> None:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    admin_dir().mkdir(parents=True, exist_ok=True)
    conn = sqlite3.connect(str(db_path()), timeout=10)
    try:
        conn.execute("PRAGMA journal_mode=WAL")
        conn.executescript(
            """
            CREATE TABLE IF NOT EXISTS installations (
                installation_id TEXT PRIMARY KEY,
                first_seen INTEGER NOT NULL,
                last_seen INTEGER NOT NULL,
                version TEXT NOT NULL,
                build INTEGER NOT NULL,
                reports INTEGER NOT NULL DEFAULT 1
            );
            CREATE INDEX IF NOT EXISTS idx_installations_last_seen
                ON installations(last_seen);

            CREATE TABLE IF NOT EXISTS admin_users (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                username TEXT NOT NULL,
                password_hash TEXT NOT NULL,
                created_at INTEGER NOT NULL,
                updated_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS sessions (
                token_hash TEXT PRIMARY KEY,
                csrf_token TEXT NOT NULL,
                created_at INTEGER NOT NULL,
                last_seen INTEGER NOT NULL,
                expires_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS admin_setup (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                code_hash TEXT NOT NULL,
                code_salt TEXT NOT NULL,
                created_at INTEGER NOT NULL
            );
            """
        )
        conn.commit()
    finally:
        conn.close()


def load_hmac_key(path: Path) -> bytes:
    try:
        text = path.read_text(encoding="utf-8").strip()
    except OSError as exc:
        raise RuntimeError(f"не удалось прочитать ключ подписи {path}: {exc}") from exc
    if not HEX_KEY_RE.fullmatch(text):
        raise RuntimeError(f"{path}: нужен ровно 32 байта в hex (64 hex-символа)")
    return bytes.fromhex(text)


# --------------------------------------------------------------------------
#  Пароли, сессии, одноразовый код настройки
# --------------------------------------------------------------------------

def hash_password(password: str) -> str:
    salt = secrets.token_bytes(16)
    digest = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), salt,
                                 PBKDF2_ITERATIONS)
    return f"pbkdf2_sha256${PBKDF2_ITERATIONS}${salt.hex()}${digest.hex()}"


def verify_password(password: str, stored: str) -> bool:
    parts = str(stored).split("$")
    if len(parts) != 4 or parts[0] != "pbkdf2_sha256":
        return False
    try:
        iterations = int(parts[1])
        salt = bytes.fromhex(parts[2])
        expected = bytes.fromhex(parts[3])
    except ValueError:
        return False
    if iterations < 1000 or iterations > 5_000_000 or not salt or not expected:
        return False
    actual = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), salt, iterations)
    return hmac.compare_digest(actual, expected)


def valid_username(username: str) -> bool:
    if not isinstance(username, str) or not (3 <= len(username) <= 64):
        return False
    return all(ch.isalnum() or ch in "._-@" for ch in username)


def valid_password(password: str) -> bool:
    return isinstance(password, str) and 8 <= len(password) <= 256


def normalize_setup_code(text: str) -> str:
    return re.sub(r"[\s-]+", "", text or "").upper()


def generate_setup_code() -> str:
    chars = [secrets.choice(SETUP_ALPHABET) for _ in range(SETUP_CODE_LEN)]
    groups = ["".join(chars[i:i + SETUP_GROUP_LEN])
              for i in range(0, SETUP_CODE_LEN, SETUP_GROUP_LEN)]
    return "-".join(groups)


def _setup_code_digest(salt: str, code: str) -> str:
    normalized = normalize_setup_code(code)
    return hashlib.sha256((salt + ":" + normalized).encode("utf-8")).hexdigest()


def _write_atomic(path: Path, text: str, mode: int = 0o644) -> None:
    tmp = path.with_name("." + path.name + ".tmp")
    tmp.write_text(text, encoding="utf-8", newline="\n")
    os.chmod(tmp, mode)
    os.replace(tmp, path)


def _generate_setup_code_locked() -> str:
    """Создаёт новый одноразовый код, сохраняет его хэш и файл. Вызывать под _ADMIN_LOCK."""
    code = generate_setup_code()
    salt = secrets.token_hex(16)
    now = int(time.time())
    with db() as conn:
        conn.execute(
            "INSERT INTO admin_setup (id, code_hash, code_salt, created_at) "
            "VALUES (1, ?, ?, ?) ON CONFLICT(id) DO UPDATE SET "
            "code_hash=excluded.code_hash, code_salt=excluded.code_salt, "
            "created_at=excluded.created_at",
            (_setup_code_digest(salt, code), salt, now),
        )
    _write_atomic(admin_dir() / "setup-code.txt", code + "\n")
    return code


def _clear_setup_locked() -> None:
    with db() as conn:
        conn.execute("DELETE FROM admin_setup")
    try:
        (admin_dir() / "setup-code.txt").unlink()
    except FileNotFoundError:
        pass


def _admin_exists(conn: sqlite3.Connection) -> bool:
    return conn.execute("SELECT 1 FROM admin_users WHERE id=1").fetchone() is not None


def ensure_admin_state() -> None:
    """Приводит файлы управления и БД в согласованное состояние.

    Вызывается при старте и периодически в фоновом потоке: замечает
    reset-admin, создаёт setup-code.txt при отсутствии администратора,
    убирает устаревший код после создания администратора.
    """
    with _ADMIN_LOCK:
        admin_dir().mkdir(parents=True, exist_ok=True)
        flag = admin_dir() / "reset-admin"
        with db() as conn:
            has_admin = _admin_exists(conn)
            has_setup = conn.execute(
                "SELECT 1 FROM admin_setup WHERE id=1").fetchone() is not None

        if flag.exists():
            if has_admin or not has_setup:
                with db() as conn:
                    conn.execute("DELETE FROM admin_users")
                    conn.execute("DELETE FROM sessions")
                _generate_setup_code_locked()
                print("stats: администратор сброшен, создан новый код настройки",
                      flush=True)
            try:
                flag.unlink()
            except FileNotFoundError:
                pass
            except OSError as exc:
                print(f"stats: не удалось удалить reset-admin: {exc}",
                      file=sys.stderr, flush=True)
                return
            with db() as conn:
                has_admin = _admin_exists(conn)
                has_setup = conn.execute(
                    "SELECT 1 FROM admin_setup WHERE id=1").fetchone() is not None

        if not has_admin:
            code_file = admin_dir() / "setup-code.txt"
            if not has_setup or not code_file.exists():
                _generate_setup_code_locked()
                print("stats: администратор не создан, записан admin/setup-code.txt",
                      flush=True)
        else:
            if has_setup or (admin_dir() / "setup-code.txt").exists():
                _clear_setup_locked()


def _watcher_loop(interval: float = 1.0) -> None:
    while not _STOP_EVENT.wait(interval):
        try:
            ensure_admin_state()
        except Exception as exc:  # поток не должен падать от разовой ошибки
            print(f"stats: ошибка обработки admin/: {exc}",
                  file=sys.stderr, flush=True)


# --------------------------------------------------------------------------
#  Представление страниц
# --------------------------------------------------------------------------

def fmt_ts(ts: int | None) -> str:
    if not ts:
        return "—"
    return datetime.fromtimestamp(int(ts), YEKT).strftime("%d.%m.%Y %H:%M")


def esc(value: object) -> str:
    return html.escape("" if value is None else str(value), quote=True)


CSS = """
* { box-sizing: border-box; }
body { font-family: "Segoe UI", Arial, sans-serif; background: #f6f8fb; color: #1f2933; margin: 0; line-height: 1.45; }
main { max-width: 1100px; margin: 0 auto; padding: 26px 18px 50px; }
h1 { color: #1a3a6b; margin: 0; font-size: 27px; }
h2 { color: #1a3a6b; margin-top: 28px; }
.box h2 { margin-top: 0; }
.note { color: #667; font-size: 13px; margin: 0 0 18px; }
.cards { display: flex; flex-wrap: wrap; gap: 14px; }
.card { background: #fff; border-radius: 9px; padding: 14px 20px; min-width: 150px; box-shadow: 0 2px 8px rgba(0,0,0,.06); }
.card .val { font-size: 30px; font-weight: 700; color: #1a5fb4; }
.card .lbl { color: #667; font-size: 13px; }
table { width: 100%; border-collapse: collapse; background: #fff; margin: 8px 0 20px; box-shadow: 0 1px 5px rgba(0,0,0,.05); }
th, td { text-align: left; padding: 8px 12px; border-bottom: 1px solid #e5e9ef; font-size: 14px; }
th { background: #edf2f8; color: #1a3a6b; }
.num { text-align: right; font-variant-numeric: tabular-nums; }
code { background: #eef2f7; padding: 2px 5px; border-radius: 4px; }
a { color: #1a5fb4; }
.topbar { display: flex; justify-content: space-between; align-items: center; gap: 16px; flex-wrap: wrap; margin-bottom: 10px; }
.topbar nav { display: flex; gap: 16px; align-items: center; font-size: 14px; }
.who { color: #556; }
.logout-form { display: inline; margin: 0; }
.linkbtn { background: none; border: none; color: #1a5fb4; cursor: pointer; padding: 0; font: inherit; text-decoration: underline; }
.box { background: #fff; border-radius: 10px; padding: 24px 28px; max-width: 470px; box-shadow: 0 2px 10px rgba(0,0,0,.07); margin: 26px auto 18px; }
.box.wide { max-width: 560px; }
.box p { font-size: 14px; }
label { display: block; font-size: 14px; color: #334; margin: 14px 0 4px; }
input[type=text], input[type=password] { width: 100%; padding: 9px 10px; border: 1px solid #c3ccd8; border-radius: 6px; font: inherit; }
button.primary { margin-top: 20px; padding: 10px 18px; border: 0; border-radius: 6px; background: #1a5fb4; color: #fff; font: inherit; cursor: pointer; }
button.primary:hover { background: #164e94; }
.error { background: #fdecec; color: #8a1c1c; border: 1px solid #f3c4c4; padding: 9px 12px; border-radius: 6px; margin: 14px 0 0; font-size: 14px; }
.ok { background: #eaf6ec; color: #1c5b2a; border: 1px solid #bfe0c6; padding: 9px 12px; border-radius: 6px; margin: 14px 0 0; font-size: 14px; }
.hint { font-size: 13px; color: #667; margin-top: 16px; }
.actions { margin-top: 18px; display: flex; gap: 18px; align-items: center; flex-wrap: wrap; }
"""


def html_page(title: str, body: str) -> str:
    return (
        '<!DOCTYPE html>\n<html lang="ru"><head><meta charset="utf-8">\n'
        '<meta name="viewport" content="width=device-width, initial-scale=1">\n'
        '<meta name="robots" content="noindex,nofollow">\n'
        f"<title>{esc(title)} — HeatControl</title>\n"
        f"<style>{CSS}</style>\n</head><body><main>{body}</main></body></html>"
    )


def topbar(username: str | None = None, csrf: str | None = None,
           active: str = "stats") -> str:
    if not username:
        return "<h1>HeatControl — статистика установок</h1>"
    links = []
    links.append("<a href='/stats'><b>Статистика</b></a>" if active == "stats"
                 else "<a href='/stats'>Статистика</a>")
    links.append("<a href='/stats/account'><b>Аккаунт</b></a>" if active == "account"
                 else "<a href='/stats/account'>Аккаунт</a>")
    links.append(f"<span class='who'>{esc(username)}</span>")
    if csrf:
        links.append(
            "<form class='logout-form' method='post' action='/stats/logout'>"
            f"<input type='hidden' name='_csrf' value='{esc(csrf)}'>"
            "<button class='linkbtn' type='submit'>Выйти</button></form>")
    return ("<div class='topbar'><h1>HeatControl — статистика установок</h1>"
            "<nav>" + "".join(links) + "</nav></div>")


def message_page(title: str, text: str, link: str = "/stats",
                 link_text: str = "Перейти к статистике") -> str:
    body = (topbar() + "<div class='box'>" + f"<h2>{esc(title)}</h2>"
            + f"<p>{text}</p>" + f"<p><a href='{esc(link)}'>{esc(link_text)}</a></p>"
            + "</div>")
    return html_page(title, body)


def render_login(error: str | None = None, username: str = "") -> str:
    err = f"<div class='error'>{esc(error)}</div>" if error else ""
    body = topbar() + (
        "<div class='box'>"
        "<h2>Вход администратора</h2>"
        f"{err}"
        "<form method='post' action='/stats/login' autocomplete='on'>"
        "<label for='username'>Логин</label>"
        f"<input type='text' id='username' name='username' value='{esc(username)}' "
        "maxlength='64' autocomplete='username' required autofocus>"
        "<label for='password'>Пароль</label>"
        "<input type='password' id='password' name='password' maxlength='256' "
        "autocomplete='current-password' required>"
        "<button class='primary' type='submit'>Войти</button>"
        "</form>"
        "<p class='hint'>Забыли пароль? Создайте пустой файл <code>reset-admin</code> "
        "в сетевой папке <code>\\\\192.168.1.5\\HeatControlStats</code> — сервис "
        "сбросит администратора и создаст новый <code>setup-code.txt</code> для "
        "первичной настройки.</p>"
        "</div>"
        "<p><a href='/'>← На главную HeatControl</a></p>"
    )
    return html_page("Вход", body)


def render_setup(error: str | None = None, username: str = "") -> str:
    err = f"<div class='error'>{esc(error)}</div>" if error else ""
    body = topbar() + (
        "<div class='box wide'>"
        "<h2>Первичная настройка статистики</h2>"
        "<p>Администратор ещё не создан. Откройте сетевую папку "
        "<code>\\\\192.168.1.5\\HeatControlStats</code>, прочитайте одноразовый "
        "код из файла <code>setup-code.txt</code> и задайте логин и пароль.</p>"
        f"{err}"
        "<form method='post' action='/stats/setup' autocomplete='off'>"
        "<label for='code'>Код настройки</label>"
        "<input type='text' id='code' name='code' placeholder='XXXX-XXXX-XXXX' "
        "maxlength='64' autocomplete='off' spellcheck='false' required autofocus>"
        "<label for='username'>Логин администратора</label>"
        f"<input type='text' id='username' name='username' value='{esc(username)}' "
        "maxlength='64' autocomplete='username' required>"
        "<label for='password'>Пароль</label>"
        "<input type='password' id='password' name='password' minlength='8' "
        "maxlength='256' autocomplete='new-password' required>"
        "<label for='password2'>Повторите пароль</label>"
        "<input type='password' id='password2' name='password2' minlength='8' "
        "maxlength='256' autocomplete='new-password' required>"
        "<button class='primary' type='submit'>Сохранить и войти</button>"
        "</form>"
        "<p class='hint'>Логин: 3–64 символа — буквы, цифры, <code>.</code>, "
        "<code>_</code>, <code>-</code>, <code>@</code>. Пароль: не короче 8 "
        "символов. После сохранения код настройки удаляется, а страница "
        "настройки закрывается.</p>"
        "</div>"
        "<p><a href='/'>← На главную HeatControl</a></p>"
    )
    return html_page("Настройка", body)


def render_account(username: str, csrf: str, error: str | None = None,
                   saved: bool = False, new_username: str | None = None) -> str:
    msg = ""
    if saved:
        msg = "<div class='ok'>Логин и пароль сохранены. Другие сессии завершены.</div>"
    if error:
        msg += f"<div class='error'>{esc(error)}</div>"
    value = username if new_username is None else new_username
    body = topbar(username, csrf, active="account") + (
        "<div class='box wide'>"
        "<h2>Аккаунт администратора</h2>"
        f"{msg}"
        "<form method='post' action='/stats/account' autocomplete='off'>"
        f"<input type='hidden' name='_csrf' value='{esc(csrf)}'>"
        "<label for='current_password'>Текущий пароль (обязательно)</label>"
        "<input type='password' id='current_password' name='current_password' "
        "maxlength='256' autocomplete='current-password' required>"
        "<label for='username'>Логин</label>"
        f"<input type='text' id='username' name='username' value='{esc(value)}' "
        "maxlength='64' autocomplete='username' required>"
        "<label for='new_password'>Новый пароль (можно оставить пустым)</label>"
        "<input type='password' id='new_password' name='new_password' minlength='8' "
        "maxlength='256' autocomplete='new-password'>"
        "<label for='new_password2'>Повторите новый пароль</label>"
        "<input type='password' id='new_password2' name='new_password2' minlength='8' "
        "maxlength='256' autocomplete='new-password'>"
        "<button class='primary' type='submit'>Сохранить изменения</button>"
        "</form>"
        "<p class='hint'>Для смены логина или пароля введите текущий пароль. "
        "Пароль: не короче 8 символов. После сохранения все остальные сессии "
        "будут завершены.</p>"
        "</div>"
        "<p><a href='/stats'>← К статистике</a></p>"
    )
    return html_page("Аккаунт", body)


def collect_dashboard() -> dict:
    now = int(time.time())
    with db() as conn:
        total, active7, active30, new24, reports = conn.execute(
            """
            SELECT COUNT(*),
                   COALESCE(SUM(CASE WHEN last_seen >= ? THEN 1 ELSE 0 END), 0),
                   COALESCE(SUM(CASE WHEN last_seen >= ? THEN 1 ELSE 0 END), 0),
                   COALESCE(SUM(CASE WHEN first_seen >= ? THEN 1 ELSE 0 END), 0),
                   COALESCE(SUM(reports), 0)
            FROM installations
            """,
            (now - 7 * 86400, now - 30 * 86400, now - 24 * 3600),
        ).fetchone()
        versions = conn.execute(
            "SELECT version, build, COUNT(*) AS n, MAX(last_seen) AS last "
            "FROM installations GROUP BY version, build"
        ).fetchall()
        recent = conn.execute(
            "SELECT installation_id, first_seen, last_seen, version, build, reports "
            "FROM installations ORDER BY last_seen DESC LIMIT 200"
        ).fetchall()

    def ver_key(row):
        m = VERSION_RE.match(row["version"])
        nums = tuple(int(x) for x in m.groups()) if m else (-1, -1, -1)
        return (nums, int(row["build"]))
    versions = sorted(versions, key=ver_key, reverse=True)
    return {"total": total, "active7": active7, "active30": active30,
            "new24": new24, "reports": reports, "versions": versions,
            "recent": recent}


def render_dashboard(data: dict, username: str, csrf: str) -> str:
    version_rows = "\n".join(
        f"<tr><td>{esc(r['version'])}</td><td>{int(r['build'])}</td>"
        f"<td class='num'>{int(r['n'])}</td><td>{fmt_ts(r['last'])}</td></tr>"
        for r in data["versions"]
    )
    if not version_rows:
        version_rows = "<tr><td colspan='4'>Пока нет данных</td></tr>"
    recent_rows = "\n".join(
        f"<tr><td><code>{esc(r['installation_id'])}</code></td>"
        f"<td>{esc(r['version'])} / {int(r['build'])}</td>"
        f"<td>{fmt_ts(r['first_seen'])}</td><td>{fmt_ts(r['last_seen'])}</td>"
        f"<td class='num'>{int(r['reports'])}</td></tr>"
        for r in data["recent"]
    )
    if not recent_rows:
        recent_rows = "<tr><td colspan='5'>Пока нет данных</td></tr>"
    body = topbar(username, csrf, active="stats") + f"""
<p class="note">Только установки с включённой отправкой статистики. Время — Екатеринбург (UTC+5).
Хранятся обезличенный ID, версия, сборка и время обращения.</p>
<div class="cards">
<div class="card"><div class="val">{int(data['total'])}</div><div class="lbl">Всего установок</div></div>
<div class="card"><div class="val">{int(data['active7'])}</div><div class="lbl">Активны за 7 дней</div></div>
<div class="card"><div class="val">{int(data['active30'])}</div><div class="lbl">Активны за 30 дней</div></div>
<div class="card"><div class="val">{int(data['new24'])}</div><div class="lbl">Новых за 24 часа</div></div>
<div class="card"><div class="val">{int(data['reports'])}</div><div class="lbl">Отчётов получено</div></div>
</div>
<h2>Версии и сборки</h2>
<table><tr><th>Версия</th><th>Сборка</th><th class="num">Установок</th><th>Последний отчёт</th></tr>
{version_rows}</table>
<h2>Последние отчёты</h2>
<table><tr><th>ID установки</th><th>Версия / сборка</th><th>Первый отчёт</th><th>Последний отчёт</th><th class="num">Отчётов</th></tr>
{recent_rows}</table>
<p><a href="/">← На главную HeatControl</a></p>
"""
    return html_page("Статистика установок", body)


# --------------------------------------------------------------------------
#  HTTP
# --------------------------------------------------------------------------

class Handler(BaseHTTPRequestHandler):
    server_version = "HeatControlStats/2.0"
    sys_version = ""

    # ---- низкоуровневая отправка ответов ----

    def _common_headers(self) -> None:
        self.send_header("X-Robots-Tag", "noindex, nofollow")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("X-Frame-Options", "DENY")

    def _send(self, status: int, body: bytes | str = b"",
              content_type: str | None = None, headers: list | None = None,
              cookies: list | None = None) -> None:
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(status)
        if content_type:
            self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self._common_headers()
        for name, value in (headers or []):
            self.send_header(name, value)
        for cookie in (cookies or []):
            self.send_header("Set-Cookie", cookie)
        self.end_headers()
        if body:
            self.wfile.write(body)

    def _html(self, status: int, text: str, cookies: list | None = None,
              headers: list | None = None) -> None:
        extra = [("Content-Security-Policy", CSP)] + list(headers or [])
        self._send(status, text, "text/html; charset=utf-8",
                   headers=extra, cookies=cookies)

    def _json(self, status: int, payload: dict) -> None:
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self._send(status, body, "application/json; charset=utf-8")

    def _empty(self, status: int) -> None:
        self._send(status, b"")

    def _redirect(self, location: str, cookies: list | None = None) -> None:
        self._send(303, b"", headers=[("Location", location)], cookies=cookies)

    def _plain(self, status: int, text: str) -> None:
        self._send(status, text + "\n", "text/plain; charset=utf-8")

    # ---- формы, cookie, сессии ----

    def _parse_form(self) -> tuple[int, dict | None]:
        ctype = (self.headers.get("Content-Type") or "").split(";", 1)[0].strip().lower()
        if ctype != "application/x-www-form-urlencoded":
            return 400, None
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            return 400, None
        if length <= 0:
            return 400, None
        if length > MAX_FORM_BODY:
            return 413, None
        try:
            text = self.rfile.read(length).decode("utf-8")
        except UnicodeDecodeError:
            return 400, None
        try:
            raw = parse_qs(text, keep_blank_values=True, max_num_fields=64)
        except ValueError:
            return 400, None
        return 200, {k: (v[0] if v else "") for k, v in raw.items()}

    @staticmethod
    def _session_cookie(token: str) -> str:
        return (f"{SESSION_COOKIE}={token}; Max-Age={SESSION_TTL}; Path=/stats; "
                "HttpOnly; Secure; SameSite=Lax")

    @staticmethod
    def _clear_cookie() -> str:
        return (f"{SESSION_COOKIE}=; Max-Age=0; Path=/stats; "
                "HttpOnly; Secure; SameSite=Lax")

    def _session_token(self) -> str | None:
        raw = self.headers.get("Cookie", "")
        if not raw:
            return None
        jar = SimpleCookie()
        try:
            jar.load(raw)
        except CookieError:
            return None
        morsel = jar.get(SESSION_COOKIE)
        return morsel.value if morsel is not None and morsel.value else None

    def _load_session(self) -> dict | None:
        token = self._session_token()
        if not token:
            return None
        token_hash = hashlib.sha256(token.encode("utf-8")).hexdigest()
        now = int(time.time())
        with db() as conn:
            row = conn.execute(
                "SELECT csrf_token, expires_at FROM sessions WHERE token_hash=?",
                (token_hash,)).fetchone()
            if row is None:
                return None
            if int(row["expires_at"]) <= now:
                conn.execute("DELETE FROM sessions WHERE token_hash=?", (token_hash,))
                return None
            conn.execute(
                "UPDATE sessions SET last_seen=?, expires_at=? WHERE token_hash=?",
                (now, now + SESSION_TTL, token_hash))
            return {"token_hash": token_hash, "csrf": row["csrf_token"]}

    @staticmethod
    def _new_session(conn: sqlite3.Connection, now: int) -> tuple[str, str]:
        token = secrets.token_urlsafe(32)
        csrf = secrets.token_urlsafe(32)
        conn.execute(
            "INSERT INTO sessions (token_hash, csrf_token, created_at, last_seen, expires_at) "
            "VALUES (?, ?, ?, ?, ?)",
            (hashlib.sha256(token.encode("utf-8")).hexdigest(), csrf, now, now,
             now + SESSION_TTL))
        return token, csrf

    def _get_admin(self) -> sqlite3.Row | None:
        with db() as conn:
            return conn.execute(
                "SELECT id, username, password_hash FROM admin_users WHERE id=1"
            ).fetchone()

    # ---- маршрутизация ----

    def do_GET(self) -> None:
        path = urlsplit(self.path).path
        if path == "/api/health":
            self._json(200, {"ok": True, "admin_configured": self._get_admin() is not None})
            return
        if path in ("/stats", "/stats/"):
            self._handle_stats_page()
            return
        if path == "/stats/setup":
            if self._get_admin() is not None:
                self._html(404, message_page(
                    "Настройка уже завершена",
                    "Администратор создан, страница первичной настройки закрыта."))
                return
            self._html(200, render_setup())
            return
        if path == "/stats/login":
            self._redirect("/stats/setup" if self._get_admin() is None else "/stats")
            return
        if path == "/stats/account":
            self._handle_account_page()
            return
        self._empty(404)

    def do_POST(self) -> None:
        path = urlsplit(self.path).path
        if path == "/api/stats":
            self._handle_stats_post()
        elif path == "/stats/login":
            self._handle_login_post()
        elif path == "/stats/setup":
            self._handle_setup_post()
        elif path == "/stats/account":
            self._handle_account_post()
        elif path == "/stats/logout":
            self._handle_logout_post()
        else:
            self._empty(404)

    # ---- статистика ----

    def _handle_stats_page(self) -> None:
        sess = self._load_session()
        admin = self._get_admin()
        if admin is None:
            self._redirect("/stats/setup")
            return
        if sess is None:
            self._html(200, render_login())
            return
        try:
            data = collect_dashboard()
        except Exception as exc:
            print(f"stats dashboard error: {exc}", file=sys.stderr, flush=True)
            self._plain(500, "Ошибка базы данных")
            return
        self._html(200, render_dashboard(data, admin["username"], sess["csrf"]))

    def _handle_stats_post(self) -> None:
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = -1
        if length <= 0:
            self._empty(400)
            return
        if length > MAX_BODY:
            self._empty(413)
            return
        try:
            raw = self.rfile.read(length)
            data = json.loads(raw.decode("utf-8"))
        except Exception:
            self._empty(400)
            return
        if not isinstance(data, dict) or set(data.keys()) != {
                "installation_id", "version", "build", "signature"}:
            self._empty(400)
            return
        installation_id = data.get("installation_id")
        version = data.get("version")
        build = data.get("build")
        signature = data.get("signature")
        if not isinstance(installation_id, str) or not INSTALL_RE.fullmatch(installation_id):
            self._empty(400)
            return
        if not isinstance(version, str) or not VERSION_RE.fullmatch(version):
            self._empty(400)
            return
        if isinstance(build, bool) or not isinstance(build, int) or not (0 <= build <= 2_000_000_000):
            self._empty(400)
            return
        if not isinstance(signature, str) or not SIGNATURE_RE.fullmatch(signature):
            self._empty(400)
            return

        canonical = f"HCSTAT1|{installation_id}|{version}|{build}"
        expected = hmac.new(HMAC_KEY, canonical.encode("utf-8"), hashlib.sha256).hexdigest()
        if not hmac.compare_digest(expected, signature):
            self._empty(401)
            return

        now = int(time.time())
        try:
            with db() as conn:
                conn.execute(
                    """
                    INSERT INTO installations
                        (installation_id, first_seen, last_seen, version, build, reports)
                    VALUES (?, ?, ?, ?, ?, 1)
                    ON CONFLICT(installation_id) DO UPDATE SET
                        last_seen = excluded.last_seen,
                        version = excluded.version,
                        build = excluded.build,
                        reports = reports + 1
                    """,
                    (installation_id, now, now, version, build),
                )
        except Exception as exc:
            print(f"stats write error: {exc}", file=sys.stderr, flush=True)
            self._json(500, {"ok": False})
            return
        self._empty(204)

    # ---- вход ----

    def _handle_login_post(self) -> None:
        status, form = self._parse_form()
        if form is None:
            self._plain(status, "Некорректная форма")
            return
        admin = self._get_admin()
        if admin is None:
            self._redirect("/stats/setup")
            return
        username = form.get("username", "").strip()
        password = form.get("password", "")
        password_ok = verify_password(password, admin["password_hash"])
        name_ok = hmac.compare_digest(
            str(admin["username"]).casefold(), username.casefold())
        if not (password_ok and name_ok):
            self._html(401, render_login("Неверный логин или пароль.", username))
            return
        now = int(time.time())
        with db() as conn:
            conn.execute("DELETE FROM sessions WHERE expires_at <= ?", (now,))
            token, _csrf = self._new_session(conn, now)
        self._redirect("/stats", cookies=[self._session_cookie(token)])

    # ---- первичная настройка ----

    def _setup_code_matches(self, code: str) -> bool:
        with db() as conn:
            row = conn.execute(
                "SELECT code_hash, code_salt FROM admin_setup WHERE id=1").fetchone()
        if row is None:
            return False
        normalized = normalize_setup_code(code)
        if not normalized:
            return False
        actual = _setup_code_digest(row["code_salt"], normalized)
        return hmac.compare_digest(actual, row["code_hash"])

    def _handle_setup_post(self) -> None:
        with _ADMIN_LOCK:
            if self._get_admin() is not None:
                self._html(404, message_page(
                    "Настройка уже завершена",
                    "Администратор создан, страница первичной настройки закрыта."))
                return
            status, form = self._parse_form()
            if form is None:
                self._plain(status, "Некорректная форма")
                return
            code = form.get("code", "")
            username = form.get("username", "").strip()
            password = form.get("password", "")
            password2 = form.get("password2", "")

            if not self._setup_code_matches(code):
                self._html(400, render_setup(
                    "Неверный код настройки. Проверьте код в файле setup-code.txt.",
                    username))
                return
            error = None
            if not valid_username(username):
                error = ("Логин: от 3 до 64 символов; допустимы буквы, цифры, "
                         "точка, дефис, подчёркивание и @.")
            elif not valid_password(password):
                error = "Пароль должен содержать от 8 до 256 символов."
            elif password != password2:
                error = "Пароли не совпадают."
            if error:
                self._html(400, render_setup(error, username))
                return

            now = int(time.time())
            password_hash = hash_password(password)
            token = secrets.token_urlsafe(32)
            csrf = secrets.token_urlsafe(32)
            with db() as conn:
                conn.execute("DELETE FROM admin_users")
                conn.execute("DELETE FROM sessions")
                conn.execute("DELETE FROM admin_setup")
                conn.execute(
                    "INSERT INTO admin_users (id, username, password_hash, created_at, updated_at) "
                    "VALUES (1, ?, ?, ?, ?)", (username, password_hash, now, now))
                conn.execute(
                    "INSERT INTO sessions (token_hash, csrf_token, created_at, last_seen, expires_at) "
                    "VALUES (?, ?, ?, ?, ?)",
                    (hashlib.sha256(token.encode("utf-8")).hexdigest(), csrf, now, now,
                     now + SESSION_TTL))
            try:
                (admin_dir() / "setup-code.txt").unlink()
            except FileNotFoundError:
                pass
            print(f"stats: создан администратор {username!r}", flush=True)
            self._redirect("/stats", cookies=[self._session_cookie(token)])

    # ---- аккаунт ----

    def _handle_account_page(self) -> None:
        sess = self._load_session()
        admin = self._get_admin()
        if sess is None or admin is None:
            self._redirect("/stats")
            return
        query = parse_qs(urlsplit(self.path).query)
        saved = query.get("saved") == ["1"]
        self._html(200, render_account(admin["username"], sess["csrf"], saved=saved))

    def _handle_account_post(self) -> None:
        sess = self._load_session()
        admin = self._get_admin()
        if sess is None or admin is None:
            self._redirect("/stats")
            return
        status, form = self._parse_form()
        if form is None:
            self._plain(status, "Некорректная форма")
            return
        csrf = form.get("_csrf", "")
        if not hmac.compare_digest(csrf, str(sess["csrf"])):
            self._plain(403, "Неверный CSRF-токен")
            return
        username = str(admin["username"])
        current_password = form.get("current_password", "")
        new_username = form.get("username", "").strip() or username
        new_password = form.get("new_password", "")
        new_password2 = form.get("new_password2", "")
        if not verify_password(current_password, admin["password_hash"]):
            self._html(400, render_account(
                username, sess["csrf"], error="Неверный текущий пароль.",
                new_username=new_username))
            return
        error = None
        if not valid_username(new_username):
            error = ("Логин: от 3 до 64 символов; допустимы буквы, цифры, "
                     "точка, дефис, подчёркивание и @.")
        elif new_password and not valid_password(new_password):
            error = "Новый пароль должен содержать от 8 до 256 символов."
        elif new_password != new_password2:
            error = "Новые пароли не совпадают."
        elif new_username == username and not new_password:
            error = "Укажите новый логин или новый пароль."
        if error:
            self._html(400, render_account(
                username, sess["csrf"], error=error, new_username=new_username))
            return
        now = int(time.time())
        password_hash = (hash_password(new_password) if new_password
                         else admin["password_hash"])
        token = secrets.token_urlsafe(32)
        csrf = secrets.token_urlsafe(32)
        with db() as conn:
            conn.execute(
                "UPDATE admin_users SET username=?, password_hash=?, updated_at=? WHERE id=1",
                (new_username, password_hash, now))
            conn.execute("DELETE FROM sessions")
            conn.execute(
                "INSERT INTO sessions (token_hash, csrf_token, created_at, last_seen, expires_at) "
                "VALUES (?, ?, ?, ?, ?)",
                (hashlib.sha256(token.encode("utf-8")).hexdigest(), csrf, now, now,
                 now + SESSION_TTL))
        print("stats: логин/пароль администратора изменены", flush=True)
        self._redirect("/stats/account?saved=1",
                       cookies=[self._session_cookie(token)])

    def _handle_logout_post(self) -> None:
        sess = self._load_session()
        if sess is None:
            self._redirect("/stats")
            return
        status, form = self._parse_form()
        if form is None:
            self._plain(status, "Некорректная форма")
            return
        csrf = form.get("_csrf", "")
        if not hmac.compare_digest(csrf, str(sess["csrf"])):
            self._plain(403, "Неверный CSRF-токен")
            return
        with db() as conn:
            conn.execute("DELETE FROM sessions WHERE token_hash=?", (sess["token_hash"],))
        self._redirect("/stats", cookies=[self._clear_cookie()])

    def log_message(self, fmt: str, *args) -> None:
        # Не пишем в stdout каждый запрос; ошибки обработчиков выводятся отдельно.
        return


class StatsHTTPServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def main(argv: list[str] | None = None) -> int:
    global DATA_DIR, HMAC_KEY
    ap = argparse.ArgumentParser(description="HeatControl stats server")
    ap.add_argument("--data-dir", default="/data")
    ap.add_argument("--hmac-key-file", default=None,
                    help="файл с 32-байтным секретом в hex (по умолчанию <data>/hmac.key)")
    ap.add_argument("--port", type=int, default=18081)
    ap.add_argument("--host", default="0.0.0.0")
    args = ap.parse_args(argv)
    DATA_DIR = Path(args.data_dir)
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    admin_dir().mkdir(parents=True, exist_ok=True)
    key_file = Path(args.hmac_key_file) if args.hmac_key_file else DATA_DIR / "hmac.key"
    try:
        HMAC_KEY = load_hmac_key(key_file)
    except RuntimeError as exc:
        print(f"stats server: {exc}", file=sys.stderr, flush=True)
        return 2
    init_db()
    ensure_admin_state()
    _STOP_EVENT.clear()
    watcher = threading.Thread(target=_watcher_loop, name="admin-watcher", daemon=True)
    watcher.start()
    server = StatsHTTPServer((args.host, args.port), Handler)
    print(f"HeatControl stats server on {args.host}:{args.port}, data {DATA_DIR}",
          flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        _STOP_EVENT.set()
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
