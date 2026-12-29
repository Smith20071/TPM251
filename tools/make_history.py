#!/usr/bin/env python3
"""Сгенерировать историю изменений HeatControl из tools/release_notes/*.txt.

Один источник — release_notes. Результат:
  build/data/help/history.html — страница справки (открывается через F1/меню);
  build/data/help/history.txt  — текстовая копия в комплекте справки;
  history.txt                  — копия рядом с README (и в установщике).

Формат release note: первая строка «Дата: ДД.ММ.ГГГГ», заголовок с # и пункты.
"""
from __future__ import annotations

import html
import re
import sys
from datetime import datetime
from pathlib import Path

from help_nav import inject_help_nav


def parse_key(name: str):
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", name)
    return tuple(map(int, m.groups())) if m else None


def load_entries(root: Path):
    entries = []
    notes_dir = root / "tools" / "release_notes"
    for path in sorted(notes_dir.glob("*.txt")):
        key = parse_key(path.stem)
        if key is None:
            continue
        date = ""
        lines = []
        for raw in path.read_text(encoding="utf-8-sig").splitlines():
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            if line.lower().startswith("дата:"):
                date = line.split(":", 1)[1].strip()
                continue
            for prefix in ("- ", "— ", "• ", "* "):
                if line.startswith(prefix):
                    line = line[len(prefix):].strip()
                    break
            if line:
                lines.append(line)
        if not date:
            date = datetime.fromtimestamp(path.stat().st_mtime).strftime("%d.%m.%Y")
        entries.append({"version": path.stem, "key": key, "date": date, "lines": lines})
    entries.sort(key=lambda e: e["key"], reverse=True)
    return entries


def text_version(entries):
    out = ["HeatControl — история изменений", "=" * 40, ""]
    for e in entries:
        out.append(f"{e['version']} — {e['date']}")
        out.append("-" * 40)
        for line in e["lines"]:
            out.append("  • " + line)
        out.append("")
    out.append("Источник: tools/release_notes. Страница в справке: history.html.")
    return "\r\n".join(out) + "\r\n"


def html_version(entries, latest_version):
    esc = html.escape
    parts = [
        "<!DOCTYPE html>", "<html lang=\"ru\"><head>", "<meta charset=\"UTF-8\">",
        "<title>HeatControl — История изменений</title>", "<style>",
        "body { font-family: \"Segoe UI\", Arial, sans-serif; font-size: 14px; color: #222; margin: 24px; line-height: 1.5; max-width: 960px; }",
        "h1 { font-size: 22px; color: #1a3a6b; border-bottom: 2px solid #1a3a6b; padding-bottom: 6px; }",
        "h2 { font-size: 18px; color: #1a3a6b; margin-top: 24px; margin-bottom: 6px; }",
        "h2 .date { font-size: 13px; color: #666; font-weight: normal; margin-left: 10px; }",
        "h2 .cur { background: #e8f2ff; color: #1a5a9b; font-size: 11px; padding: 1px 6px; border-radius: 3px; margin-left: 8px; }",
        "li { margin: 5px 0; }", ".top { font-size: 12px; color: #666; margin-top: 24px; }",
        ".toc { columns: 3; font-size: 13px; }", ".toc a { text-decoration: none; }",
        "</style></head><body>",
        "<h1>История изменений HeatControl</h1>",
        "<p>Все версии HeatControl, от новой к старой. Дата — дата выпуска версии. "
        "Краткий текст «Что нового» показывает только последнюю версию; полная история хранится здесь. "
        "Она создаётся автоматически из файлов <code>tools/release_notes</code>; "
        "рядом с README и в комплекте поставки лежит та же история в виде <code>history.txt</code>.</p>",
        "<h2 style=\"margin-top:18px\">Быстрый переход</h2>", "<div class=\"toc\">",
    ]
    for e in entries:
        parts.append(f'<a href="#v{e["version"]}">{esc(e["version"])}</a> ')
    parts.append("</div>")
    for e in entries:
        parts.append(f'<h2 id="v{e["version"]}">{esc(e["version"])}'
                     f'<span class="date">{esc(e["date"])}</span>')
        if e["version"] == latest_version:
            parts.append('<span class="cur">текущая версия</span>')
        parts.append("</h2><ul>")
        for line in e["lines"]:
            parts.append("<li>" + esc(line) + "</li>")
        parts.append("</ul>")
    parts.extend([
        "<p class=\"top\"><a href=\"index.html\">← Содержание справки</a> · "
        "Файл <code>history.txt</code> лежит рядом с README и в папке справки.</p>",
        "</body></html>",
    ])
    return "\n".join(parts) + "\n"


def generate_history(root: Path, help_dir: Path | None = None, txt_paths=None):
    root = Path(root)
    help_dir = Path(help_dir) if help_dir else root / "build" / "data" / "help"
    help_dir.mkdir(parents=True, exist_ok=True)
    entries = load_entries(root)
    if not entries:
        raise SystemExit("История: не найдены release notes")
    try:
        latest = (root / "include" / "Version.h").read_text(encoding="utf-8")
        m = re.search(r'kAppVersion\s*=\s*"([^"]+)"', latest)
        latest_version = m.group(1) if m else entries[0]["version"]
    except Exception:
        latest_version = entries[0]["version"]
    html_text = html_version(entries, latest_version)
    text = text_version(entries)
    (help_dir / "history.html").write_text(html_text, encoding="utf-8", newline="\n")
    (help_dir / "history.txt").write_text(text, encoding="utf-8-sig", newline="")
    for p in (txt_paths or []):
        p = Path(p)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8-sig", newline="")
    inject_help_nav(help_dir, root)
    return entries


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    root = Path(__file__).resolve().parent.parent
    entries = generate_history(root, root / "build" / "data" / "help", [root / "history.txt"])
    print(f"История: {len(entries)} версий; {entries[0]['version']} … {entries[-1]['version']}")
