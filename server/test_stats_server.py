#!/usr/bin/env python3
"""Тесты stats-сервиса HeatControl (только стандартная библиотека).

Запуск:  python server/test_stats_server.py -v
Каждый тест поднимает отдельный экземпляр stats_server.py с временным
каталогом данных на 127.0.0.1, поэтому рабочая БД/сервер не затрагиваются.
"""
from __future__ import annotations

import hashlib
import hmac
import http.client
import json
import re
import secrets
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.parse
from pathlib import Path

SERVER = Path(__file__).resolve().with_name("stats_server.py")
SESSION_COOKIE = "hc_stats_session"


def free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


class Resp:
    def __init__(self, status: int, headers: list[tuple[str, str]], body: bytes):
        self.status = status
        self.headers = headers
        self.body = body

    def header(self, name: str) -> str | None:
        name = name.lower()
        for k, v in self.headers:
            if k.lower() == name:
                return v
        return None

    def header_all(self, name: str) -> list[str]:
        name = name.lower()
        return [v for k, v in self.headers if k.lower() == name]

    def text(self) -> str:
        return self.body.decode("utf-8", errors="replace")

    def json(self):
        return json.loads(self.body.decode("utf-8"))

    def session_cookie(self) -> str | None:
        for value in self.header_all("Set-Cookie"):
            if value.startswith(SESSION_COOKIE + "="):
                return value
        return None

    def token(self) -> str | None:
        sc = self.session_cookie()
        if not sc:
            return None
        value = sc.split(";", 1)[0].split("=", 1)[1]
        return value or None


class HttpClient:
    def __init__(self, port: int):
        self.port = port

    def request(self, method: str, path: str, body: bytes | None = None,
                headers: dict | None = None) -> Resp:
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=20)
        try:
            conn.request(method, path, body=body, headers=headers or {})
            r = conn.getresponse()
            data = r.read()
            return Resp(r.status, r.getheaders(), data)
        finally:
            conn.close()


def sign(key_hex: str, installation_id: str, version: str, build: int) -> str:
    canonical = f"HCSTAT1|{installation_id}|{version}|{build}"
    return hmac.new(bytes.fromhex(key_hex), canonical.encode("utf-8"),
                    hashlib.sha256).hexdigest()


def post_form(client: HttpClient, path: str, fields: dict, token: str | None = None,
              ip: str | None = None) -> Resp:
    body = urllib.parse.urlencode(fields).encode("utf-8")
    headers = {"Content-Type": "application/x-www-form-urlencoded"}
    if token:
        headers["Cookie"] = f"{SESSION_COOKIE}={token}"
    if ip:
        headers["X-Forwarded-For"] = ip
    return client.request("POST", path, body=body, headers=headers)


def get(client: HttpClient, path: str, token: str | None = None,
        ip: str | None = None) -> Resp:
    headers = {}
    if token:
        headers["Cookie"] = f"{SESSION_COOKIE}={token}"
    if ip:
        headers["X-Forwarded-For"] = ip
    return client.request("GET", path, headers=headers)


class ServerTestCase(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory(prefix="hcstats_test_")
        self.tmp = Path(self._tmp.name)
        self.key = secrets.token_hex(32)
        (self.tmp / "hmac.key").write_text(self.key + "\n", encoding="ascii")
        self.port = free_port()
        self.logpath = self.tmp / "server.log"
        self._log = open(self.logpath, "wb")
        self.proc = subprocess.Popen(
            [sys.executable, str(SERVER), "--data-dir", str(self.tmp),
             "--host", "127.0.0.1", "--port", str(self.port)],
            stdout=self._log, stderr=subprocess.STDOUT)
        self.client = HttpClient(self.port)
        self._wait_ready()

    def tearDown(self) -> None:
        try:
            self.proc.terminate()
            try:
                self.proc.wait(5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(5)
        finally:
            self._log.close()
            self._tmp.cleanup()

    def _wait_ready(self) -> None:
        deadline = time.time() + 20
        while time.time() < deadline:
            if self.proc.poll() is not None:
                self.fail("сервер завершился: " + self.logpath.read_text(errors="replace"))
            try:
                if self.client.request("GET", "/api/health").status == 200:
                    return
            except OSError:
                pass
            time.sleep(0.05)
        self.fail("сервер не запустился: " + self.logpath.read_text(errors="replace"))

    # ---- вспомогательные методы ----

    def read_code(self) -> str:
        return (self.tmp / "admin" / "setup-code.txt").read_text(encoding="utf-8").strip()

    def setup_admin(self, username: str = "admin1",
                    password: str = "S3cret-Pass!") -> str:
        code = self.read_code()
        r = post_form(self.client, "/stats/setup", {
            "code": code, "username": username,
            "password": password, "password2": password})
        self.assertEqual(r.status, 303, r.text()[:800])
        self.assertEqual(r.header("Location"), "/stats")
        token = r.token()
        self.assertTrue(token)
        return token

    def query(self, sql: str, params: tuple = ()) -> list[sqlite3.Row]:
        conn = sqlite3.connect(str(self.tmp / "stats.sqlite3"), timeout=10)
        conn.row_factory = sqlite3.Row
        try:
            return conn.execute(sql, params).fetchall()
        finally:
            conn.close()

    def api_post(self, payload, ip: str | None = None, raw: bytes | None = None) -> Resp:
        if raw is None:
            raw = json.dumps(payload).encode("utf-8")
        headers = {"Content-Type": "application/json"}
        if ip:
            headers["X-Forwarded-For"] = ip
        return self.client.request("POST", "/api/stats", body=raw, headers=headers)

    def signed_payload(self, installation_id: str = "123456789012",
                       version: str = "0.4.46", build: int = 24,
                       key: str | None = None) -> dict:
        return {"installation_id": installation_id, "version": version, "build": build,
                "signature": sign(key or self.key, installation_id, version, build)}

    def wait_until(self, predicate, timeout: float = 12.0) -> bool:
        deadline = time.time() + timeout
        while time.time() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return bool(predicate())


class InitialAndSetupTests(ServerTestCase):
    def test_01_initial_state(self) -> None:
        r = get(self.client, "/api/health")
        self.assertEqual(r.status, 200)
        self.assertEqual(r.json()["ok"], True)
        self.assertEqual(r.json()["admin_configured"], False)

        for path in ("/stats", "/stats/"):
            r = get(self.client, path)
            self.assertEqual(r.status, 303, path)
            self.assertEqual(r.header("Location"), "/stats/setup")
        r = get(self.client, "/stats/setup")
        self.assertEqual(r.status, 200)
        self.assertIn("Код настройки", r.text())
        self.assertIn("setup-code.txt", r.text())
        code = self.read_code()
        self.assertRegex(code, r"^[A-Z2-9]{4}-[A-Z2-9]{4}-[A-Z2-9]{4}$")
        self.assertEqual(len(self.query("SELECT * FROM admin_users")), 0)
        self.assertEqual(len(self.query("SELECT * FROM admin_setup")), 1)
        self.assertEqual(len(self.query("SELECT * FROM installations")), 0)
        r = get(self.client, "/stats/account")
        self.assertEqual(r.status, 303)

    def test_02_setup_flow(self) -> None:
        code = self.read_code()
        r = post_form(self.client, "/stats/setup", {
            "code": "AAAA-AAAA-AAAA", "username": "admin1",
            "password": "S3cret-Pass!", "password2": "S3cret-Pass!"})
        self.assertEqual(r.status, 400)
        self.assertEqual(len(self.query("SELECT * FROM admin_users")), 0)
        self.assertTrue((self.tmp / "admin" / "setup-code.txt").exists())

        r = post_form(self.client, "/stats/setup", {
            "code": code, "username": "ab",
            "password": "S3cret-Pass!", "password2": "S3cret-Pass!"})
        self.assertEqual(r.status, 400)
        self.assertIn("Логин", r.text())
        self.assertEqual(len(self.query("SELECT * FROM admin_users")), 0)

        r = post_form(self.client, "/stats/setup", {
            "code": code, "username": "admin1",
            "password": "S3cret-Pass!", "password2": "other-pass"})
        self.assertEqual(r.status, 400)
        self.assertIn("не совпадают", r.text())
        self.assertEqual(len(self.query("SELECT * FROM admin_users")), 0)

        normalized = code.replace("-", "").lower()
        r = post_form(self.client, "/stats/setup", {
            "code": normalized, "username": "admin1",
            "password": "S3cret-Pass!", "password2": "S3cret-Pass!"})
        self.assertEqual(r.status, 303, r.text()[:800])
        self.assertEqual(r.header("Location"), "/stats")
        sc = r.session_cookie() or ""
        low = sc.lower()
        for attr in ("httponly", "secure", "samesite=lax", "path=/stats"):
            self.assertIn(attr, low)
        token = r.token()
        self.assertTrue(token)

        self.assertFalse((self.tmp / "admin" / "setup-code.txt").exists())
        self.assertEqual(len(self.query("SELECT * FROM admin_setup")), 0)
        rows = self.query("SELECT * FROM admin_users")
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["username"], "admin1")
        stored = rows[0]["password_hash"]
        self.assertTrue(stored.startswith("pbkdf2_sha256$600000$"))
        self.assertNotIn("S3cret-Pass!", stored)
        self.assertEqual(len(stored.split("$")), 4)

        r = get(self.client, "/stats/setup")
        self.assertEqual(r.status, 404)
        self.assertIn("закрыта", r.text())
        r = post_form(self.client, "/stats/setup", {
            "code": code, "username": "hacker",
            "password": "Another-Pass-1", "password2": "Another-Pass-1"})
        self.assertEqual(r.status, 404)
        self.assertEqual(len(self.query("SELECT * FROM admin_users")), 1)

        r = get(self.client, "/stats", token)
        self.assertEqual(r.status, 200)
        self.assertIn("Всего установок", r.text())
        self.assertIn("admin1", r.text())
        r = get(self.client, "/stats")
        self.assertEqual(r.status, 200)
        self.assertIn("Вход администратора", r.text())
        self.assertNotIn("Всего установок", r.text())

    def test_03_setup_no_attempt_limit(self) -> None:
        code = self.read_code()
        ip = "10.7.7.7"
        fields = {"code": "BBBB-BBBB-BBBB", "username": "admin1",
                  "password": "S3cret-Pass!", "password2": "S3cret-Pass!"}
        for _ in range(12):
            r = post_form(self.client, "/stats/setup", fields, ip=ip)
            self.assertEqual(r.status, 400)
        r = post_form(self.client, "/stats/setup", {
            "code": code, "username": "admin1",
            "password": "S3cret-Pass!", "password2": "S3cret-Pass!"}, ip=ip)
        self.assertEqual(r.status, 303, r.text()[:800])


class ApiTests(ServerTestCase):
    def test_10_valid_signature(self) -> None:
        r = self.api_post(self.signed_payload(), ip="10.0.0.1")
        self.assertEqual(r.status, 204, r.text())
        self.assertEqual(r.body, b"")
        rows = self.query("SELECT * FROM installations")
        self.assertEqual(len(rows), 1)
        row = rows[0]
        self.assertEqual(row["installation_id"], "123456789012")
        self.assertEqual(row["version"], "0.4.46")
        self.assertEqual(row["build"], 24)
        self.assertEqual(row["reports"], 1)
        first_seen = row["first_seen"]
        self.assertGreater(first_seen, 1700000000)

        r = self.api_post(self.signed_payload(version="0.4.47", build=25), ip="10.0.0.1")
        self.assertEqual(r.status, 204, r.text())
        row = self.query("SELECT * FROM installations")[0]
        self.assertEqual(row["reports"], 2)
        self.assertEqual(row["version"], "0.4.47")
        self.assertEqual(row["build"], 25)
        self.assertEqual(row["first_seen"], first_seen)

        r = self.api_post(self.signed_payload(installation_id="987654321098"), ip="10.0.0.2")
        self.assertEqual(r.status, 204)
        self.assertEqual(len(self.query("SELECT * FROM installations")), 2)

    def test_11_rejects_bad_signature_and_fields(self) -> None:
        valid = self.signed_payload()
        cases: list[tuple[dict, int]] = []
        missing_sig = dict(valid)
        missing_sig.pop("signature")
        cases.append((missing_sig, 400))
        cases.append(({**valid, "extra": 1}, 400))
        cases.append(({**valid, "signature": "0" * 64}, 401))
        cases.append(({**valid, "signature": valid["signature"].upper()}, 400))
        cases.append(({**valid, "signature": "zz" * 32}, 400))
        cases.append(({**valid, "signature": "a" * 63}, 400))
        cases.append(({**valid, "signature": None}, 400))
        cases.append(({**valid, "build": 25}, 401))
        cases.append(({**valid, "version": "0.4.47"}, 401))
        cases.append(({**valid, "installation_id": "123456789013"}, 401))
        cases.append((self.signed_payload(key="11" * 32), 401))
        cases.append(({**valid, "installation_id": "12345678901"}, 400))
        cases.append(({**valid, "installation_id": "abcdefghijkl"}, 400))
        cases.append(({**valid, "installation_id": 123456789012}, 400))
        cases.append(({**valid, "version": "0.4"}, 400))
        cases.append(({**valid, "version": "01.2.3"}, 400))
        cases.append(({**valid, "version": "0.4.46-beta"}, 400))
        cases.append(({**valid, "build": True}, 400))
        cases.append(({**valid, "build": "24"}, 400))
        cases.append(({**valid, "build": -1}, 400))
        cases.append(({**valid, "build": 2_000_000_001}, 400))
        for i, (payload, expected) in enumerate(cases):
            r = self.api_post(payload, ip=f"10.9.0.{i + 1}")
            self.assertEqual(r.status, expected, f"case {i}: {payload!r} -> {r.status}")
            self.assertEqual(r.body, b"")

        r = self.api_post(None, ip="10.9.1.1", raw=b"[1,2,3]")
        self.assertEqual(r.status, 400)
        r = self.api_post(None, ip="10.9.1.2", raw=b"{not json")
        self.assertEqual(r.status, 400)
        r = self.api_post(None, ip="10.9.1.3", raw=b"")
        self.assertEqual(r.status, 400)
        r = self.api_post(None, ip="10.9.1.4", raw=b"\xff\xfe")
        self.assertEqual(r.status, 400)
        self.assertEqual(len(self.query("SELECT * FROM installations")), 0)

    def test_12_size_limit_and_methods(self) -> None:
        payload = self.signed_payload()
        raw = json.dumps(payload).encode("utf-8")
        self.assertLess(len(raw), 1024)
        r = self.api_post(None, ip="10.9.2.1", raw=b"x" * 1024)
        self.assertEqual(r.status, 400)
        r = self.api_post(None, ip="10.9.2.2", raw=b"x" * 1025)
        self.assertEqual(r.status, 413)
        r = self.api_post(None, ip="10.9.2.3", raw=b"x" * 5000)
        self.assertEqual(r.status, 413)
        r = get(self.client, "/api/stats")
        self.assertEqual(r.status, 404)
        r = get(self.client, "/api/health")
        self.assertEqual(r.status, 200)
        self.assertIsNone(r.header("Set-Cookie"))
        self.assertEqual(r.header("Cache-Control"), "no-store")

    def test_13_no_rate_limit(self) -> None:
        ip = "10.20.30.40"
        for _ in range(40):
            r = self.api_post(None, ip=ip, raw=b"not json")
            self.assertEqual(r.status, 400)
        for _ in range(40):
            r = self.api_post(self.signed_payload(), ip=ip)
            self.assertEqual(r.status, 204)
            self.assertEqual(r.body, b"")
        self.assertEqual(len(self.query("SELECT * FROM installations")), 1)
        self.assertEqual(self.query("SELECT * FROM installations")[0]["reports"], 40)


class AuthTests(ServerTestCase):
    def test_20_login_flow(self) -> None:
        self.setup_admin("admin1", "S3cret-Pass!")
        r = post_form(self.client, "/stats/login", {
            "username": "admin1", "password": "wrong-password"}, ip="10.1.1.1")
        self.assertEqual(r.status, 401)
        self.assertIn("Неверный логин или пароль", r.text())
        self.assertIsNone(r.session_cookie())
        r = post_form(self.client, "/stats/login", {
            "username": "nobody", "password": "S3cret-Pass!"}, ip="10.1.1.1")
        self.assertEqual(r.status, 401)
        self.assertIsNone(r.session_cookie())
        r = post_form(self.client, "/stats/login", {
            "username": "ADMIN1", "password": "S3cret-Pass!"}, ip="10.1.1.2")
        self.assertEqual(r.status, 303, r.text()[:800])
        self.assertEqual(r.header("Location"), "/stats")
        sc = r.session_cookie() or ""
        for attr in ("httponly", "secure", "samesite=lax"):
            self.assertIn(attr, sc.lower())
        token = r.token()
        self.assertTrue(token)
        token_hash = hashlib.sha256(token.encode()).hexdigest()
        rows = self.query("SELECT * FROM sessions WHERE token_hash=?", (token_hash,))
        self.assertEqual(len(rows), 1)
        self.assertNotEqual(token_hash, token)
        self.assertEqual(len(token_hash), 64)

        r = get(self.client, "/stats", token)
        self.assertEqual(r.status, 200)
        self.assertIn("Всего установок", r.text())
        self.assertIn("admin1", r.text())
        self.assertIn("default-src 'none'", r.header("Content-Security-Policy") or "")
        self.assertEqual(r.header("X-Frame-Options"), "DENY")
        self.assertEqual(r.header("Cache-Control"), "no-store")
        r = get(self.client, "/stats", "bogus-token")
        self.assertEqual(r.status, 200)
        self.assertIn("Вход администратора", r.text())

        r = get(self.client, "/stats/login")
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats")

    def test_21_login_no_lockout_after_failures(self) -> None:
        self.setup_admin("admin1", "S3cret-Pass!")
        bad_ip = "10.5.5.5"
        for _ in range(12):
            r = post_form(self.client, "/stats/login", {
                "username": "admin1", "password": "wrong-password"}, ip=bad_ip)
            self.assertEqual(r.status, 401)
        r = post_form(self.client, "/stats/login", {
            "username": "admin1", "password": "S3cret-Pass!"}, ip=bad_ip)
        self.assertEqual(r.status, 303, r.text()[:800])
        self.assertTrue(r.token())

    def test_22_account_change_and_logout(self) -> None:
        old_token = self.setup_admin("admin1", "Old-Pass-123")
        r = get(self.client, "/stats/account", old_token)
        self.assertEqual(r.status, 200)
        self.assertIn("Аккаунт администратора", r.text())
        m = re.search(r"""name=['"]_csrf['"] value=['"]([^'"]+)['"]""", r.text())
        self.assertTrue(m)
        csrf = m.group(1)

        r = post_form(self.client, "/stats/account", {
            "current_password": "Old-Pass-123", "username": "admin2",
            "new_password": "New-Pass-456", "new_password2": "New-Pass-456"},
            token=old_token)
        self.assertEqual(r.status, 403)
        r = post_form(self.client, "/stats/account", {
            "_csrf": csrf, "current_password": "wrong-current", "username": "admin2",
            "new_password": "New-Pass-456", "new_password2": "New-Pass-456"},
            token=old_token)
        self.assertEqual(r.status, 400)
        self.assertIn("Неверный текущий пароль", r.text())
        r = post_form(self.client, "/stats/account", {
            "_csrf": csrf, "current_password": "Old-Pass-123", "username": "admin2",
            "new_password": "short", "new_password2": "short"}, token=old_token)
        self.assertEqual(r.status, 400)
        self.assertEqual(self.query("SELECT username FROM admin_users")[0]["username"],
                         "admin1")

        r = post_form(self.client, "/stats/account", {
            "_csrf": csrf, "current_password": "Old-Pass-123", "username": "admin2",
            "new_password": "New-Pass-456", "new_password2": "New-Pass-456"},
            token=old_token)
        self.assertEqual(r.status, 303, r.text()[:800])
        self.assertEqual(r.header("Location"), "/stats/account?saved=1")
        new_token = r.token()
        self.assertTrue(new_token)
        self.assertNotEqual(new_token, old_token)
        self.assertEqual(self.query("SELECT username FROM admin_users")[0]["username"],
                         "admin2")

        r = get(self.client, "/stats/account", old_token)
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats")
        r = get(self.client, "/stats", old_token)
        self.assertIn("Вход администратора", r.text())
        r = get(self.client, "/stats/account?saved=1", new_token)
        self.assertEqual(r.status, 200)
        self.assertIn("admin2", r.text())
        self.assertIn("сохранены", r.text())
        r = get(self.client, "/stats", new_token)
        self.assertEqual(r.status, 200)
        self.assertIn("Всего установок", r.text())

        r = post_form(self.client, "/stats/login", {
            "username": "admin1", "password": "Old-Pass-123"}, ip="10.2.2.1")
        self.assertEqual(r.status, 401)
        r = post_form(self.client, "/stats/login", {
            "username": "admin2", "password": "New-Pass-456"}, ip="10.2.2.1")
        self.assertEqual(r.status, 303, r.text()[:800])
        login_token = r.token()
        self.assertTrue(login_token)

        r = get(self.client, "/stats/account", login_token)
        csrf2 = re.search(r"""name=['"]_csrf['"] value=['"]([^'"]+)['"]""", r.text()).group(1)
        r = post_form(self.client, "/stats/logout", {"_csrf": csrf2}, token=login_token)
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats")
        sc = r.session_cookie() or ""
        self.assertIn("max-age=0", sc.lower())
        r = get(self.client, "/stats", login_token)
        self.assertEqual(r.status, 200)
        self.assertIn("Вход администратора", r.text())
        r = get(self.client, "/stats/account", login_token)
        self.assertEqual(r.status, 303)
        # Вторая сессия (new_token) не должна пострадать от выхода из login_token.
        r = get(self.client, "/stats", new_token)
        self.assertIn("Всего установок", r.text())
        r = post_form(self.client, "/stats/logout", {"_csrf": "wrong"}, token=new_token)
        self.assertEqual(r.status, 403)
        r = get(self.client, "/stats", new_token)
        self.assertIn("Всего установок", r.text())

    def test_23_account_requires_login(self) -> None:
        self.setup_admin()
        r = get(self.client, "/stats/account")
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats")
        r = post_form(self.client, "/stats/logout", {"_csrf": "x"})
        self.assertEqual(r.status, 303)

    def test_24_reset_admin_flag(self) -> None:
        old_code = self.read_code()
        token = self.setup_admin("admin1", "S3cret-Pass!")
        flag = self.tmp / "admin" / "reset-admin"
        flag.write_text("", encoding="utf-8")

        def reset_done() -> bool:
            if flag.exists():
                return False
            if len(self.query("SELECT * FROM admin_users")) != 0:
                return False
            code_file = self.tmp / "admin" / "setup-code.txt"
            if not code_file.exists():
                return False
            return code_file.read_text(encoding="utf-8").strip() != old_code

        self.assertTrue(self.wait_until(reset_done), "reset-admin не обработан")
        new_code = self.read_code()
        self.assertNotEqual(new_code, old_code)
        self.assertEqual(len(self.query("SELECT * FROM admin_setup")), 1)
        self.assertEqual(len(self.query("SELECT * FROM sessions")), 0)
        r = get(self.client, "/stats", token)
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats/setup")
        r = get(self.client, "/stats")
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats/setup")
        r = get(self.client, "/stats/setup")
        self.assertEqual(r.status, 200)
        token2 = self.setup_admin("newadmin", "Another-Pass-789")
        r = get(self.client, "/stats", token2)
        self.assertEqual(r.status, 200)
        self.assertIn("newadmin", r.text())
        self.assertFalse((self.tmp / "admin" / "setup-code.txt").exists())

        # Повторный сброс тоже работает и выдаёт ещё один новый код.
        flag.write_text("", encoding="utf-8")
        self.assertTrue(self.wait_until(
            lambda: not flag.exists()
            and len(self.query("SELECT * FROM admin_users")) == 0
            and (self.tmp / "admin" / "setup-code.txt").exists()
            and self.read_code() not in (old_code, new_code)))
        r = get(self.client, "/stats", token2)
        self.assertEqual(r.status, 303)
        self.assertEqual(r.header("Location"), "/stats/setup")


if __name__ == "__main__":
    unittest.main(verbosity=2)
