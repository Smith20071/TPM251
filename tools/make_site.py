#!/usr/bin/env python3
"""Сгенерировать статический сайт HeatControl из release/updates/update.json.

Сайт не копирует пакеты обновлений: ссылки ведут в реальные файлы
/updates/<версия>/. В site/help копируется существующая HTML-справка.
Использование: python tools/make_site.py [--updates DIR] [--site DIR]
"""
from __future__ import annotations

import argparse
import hashlib
import html
import json
import shutil
from pathlib import Path

from help_nav import inject_help_nav


def parse_changes_block(block: str) -> tuple[str, list[str]]:
    lines = [line.strip() for line in block.splitlines() if line.strip()]
    title = lines[0] if lines else "Изменения"
    items = []
    for line in lines[1:]:
        for prefix in ("- ", "— ", "• ", "* "):
            if line.startswith(prefix):
                line = line[len(prefix):].strip()
                break
        if line:
            items.append(line)
    return title, items


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def build_site(root: Path, updates_root: Path, site_dir: Path) -> Path:
    manifest = json.loads((updates_root / "update.json").read_text(encoding="utf-8"))
    if manifest.get("format") != 2:
        raise SystemExit("make_site: ожидался update.json формата 2")
    version = manifest["version"]
    build = manifest["build"]
    package = manifest["package"]
    package_path = updates_root / version / package["file"]
    if not package_path.is_file():
        raise SystemExit(f"make_site: нет пакета обновления {package_path}")
    setup_name = f"HeatControl_Setup_{version}.exe"
    setup_path = updates_root / version / setup_name
    setup_available = setup_path.is_file()
    setup_size = setup_path.stat().st_size if setup_available else 0
    setup_sha = sha256_file(setup_path) if setup_available else ""

    title, items = parse_changes_block(manifest["changes"][0]) if manifest.get("changes") else ("Изменения", [])
    item_html = "\n".join(f"<li>{html.escape(item)}</li>" for item in items)

    if setup_available:
        installer_block = (
            f'<a class="btn primary" href="/updates/{version}/{setup_name}">'
            f'Скачать установщик {version}</a>\n'
            f'<p class="meta">Размер: {setup_size / (1024 * 1024):.1f} МБ · SHA-256: '
            f'<code>{setup_sha}</code></p>'
        )
    else:
        installer_block = '<p class="warn">Установщик этой версии пока не опубликован.</p>'

    page = f"""<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>HeatControl — управление муфельными печами</title>
<link rel="icon" type="image/x-icon" href="/favicon.ico">
<style>
body {{ font-family: "Segoe UI", Arial, sans-serif; color:#1f2933; margin:0; line-height:1.55; background:#f6f8fb; }}
main {{ max-width: 900px; margin: 0 auto; padding: 36px 20px 56px; }}
header {{ background:#1a3a6b; color:#fff; padding:28px 20px; }}
header .wrap {{ max-width:900px; margin:0 auto; }}
h1 {{ margin:0 0 4px; font-size:34px; }}
.subtitle {{ margin:0; opacity:.9; }}
.card {{ background:#fff; border-radius:10px; padding:22px 26px; margin:20px 0; box-shadow:0 2px 10px rgba(0,0,0,.07); }}
h2 {{ color:#1a3a6b; margin-top:0; }}
.btn {{ display:inline-block; padding:12px 20px; border-radius:7px; text-decoration:none; font-weight:600; margin:4px 8px 4px 0; }}
.primary {{ background:#1a5fb4; color:#fff; }}
.secondary {{ background:#e8eef8; color:#1a3a6b; }}
.meta {{ color:#555; font-size:13px; word-break:break-all; }}
code {{ background:#eef2f7; padding:2px 5px; border-radius:4px; }}
ul {{ padding-left:22px; }}
.note {{ background:#fff8e0; border-left:4px solid #e0b040; padding:12px 16px; }}
.nav a {{ color:#1a5fb4; margin-right:18px; }}
footer {{ color:#667; font-size:13px; margin-top:28px; }}
a {{ color:#1a5fb4; }}
</style>
</head>
<body>
<header><div class="wrap">
<h1>HeatControl</h1>
<p class="subtitle">Управление муфельными и лабораторными электропечами через ОВЕН ТРМ251</p>
</div></header>
<main>
<div class="nav"><a href="/">Главная</a><a href="/help/index.html">Справка</a><a href="/updates/">Все версии</a></div>

<div class="card">
<h2>Текущая версия: {version} (сборка {build})</h2>
<p>HeatControl ведёт библиотеку рецептов и технологических карт термообработки,
управляет печами по Modbus TCP или RS-485, показывает температуру и состояние,
пишет журнал событий и телеметрию.</p>
{installer_block}
<a class="btn secondary" href="/updates/{version}/{html.escape(package['file'])}">Пакет обновления {version}</a>
<p class="meta">Размер пакета: {package['size'] / (1024 * 1024):.1f} МБ · SHA-256: <code>{html.escape(package['sha256'])}</code></p>
</div>

<div class="card">
<h2>Если на рабочем компьютере нет интернета</h2>
<p>Скачайте установщик на устройстве с доступом в интернет и перенесите файл на рабочий компьютер.</p>
<ol>
<li>Закройте HeatControl.</li>
<li>Запустите установщик и выберите ту же папку, где установлена программа
(обычно <code>C:\\hc</code>).</li>
<li>Установите новую версию поверх старой. База данных, настройки, рецепты,
технологические карты и журнал в <code>data\\</code> сохранятся.</li>
</ol>
<p>Все файлы версий находятся в <a href="/updates/">/updates/</a> — можно открыть
нужную версию и скачать установщик или пакет обновления напрямую.</p>
<p class="note">Перед ручной установкой можно скопировать <code>data\\heatcontrol.db</code>
в безопасное место. Удалять папку программы перед обновлением не нужно.</p>
</div>

<div class="card">
<h2>{html.escape(title)}</h2>
<ul>{item_html}</ul>
<p><a href="/help/history.html">Полная история версий</a> · <a href="/help/index.html">Справка</a></p>
</div>
<footer>HeatControl · i.s.kuznetcov@mail.ru</footer>
</main>
</body>
</html>
"""
    site_dir.mkdir(parents=True, exist_ok=True)
    (site_dir / "index.html").write_text(page, encoding="utf-8", newline="\n")
    help_src = root / "build" / "data" / "help"
    help_dst = site_dir / "help"
    inject_help_nav(help_src, root)
    if help_dst.exists():
        shutil.rmtree(help_dst)
    shutil.copytree(help_src, help_dst)
    shutil.copyfile(help_src / "favicon.ico", site_dir / "favicon.ico")
    return site_dir / "index.html"


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser()
    ap.add_argument("--updates", default=str(root / "release" / "updates"))
    ap.add_argument("--site", default=str(root / "release" / "site"))
    args = ap.parse_args()
    path = build_site(root, Path(args.updates), Path(args.site))
    print(f"Сайт: {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
