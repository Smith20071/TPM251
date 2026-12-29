#!/usr/bin/env python3
"""Добавить favicon и верхнюю навигацию на все страницы справки HeatControl."""
from __future__ import annotations

import posixpath
import re
import shutil
import sys
from pathlib import Path

# Порядок страниц для ссылок «Предыдущая / Следующая». Страницы, которых
# здесь нет, будут добавлены в конец в алфавитном порядке.
ORDER = [
    "index.html",
    "getting_started.html",
    "concepts.html",
    "notes.html",
    "process.html",
    "process_steels.html",
    "recipes.html",
    "routes.html",
    "warmup.html",
    "example_quenching.html",
    "devices.html",
    "pid_tuning.html",
    "dictionaries/materials.html",
    "dictionaries/modes.html",
    "dictionaries/cooling.html",
    "dictionaries/defaults.html",
    "edit_default.html",
    "default_routes.html",
    "curves.html",
    "exclusions.html",
    "trm251_setup.html",
    "example_usr_dr164_wifi.html",
    "connections.html",
    "settings.html",
    "updates.html",
    "import.html",
    "exchange.html",
    "telemetry.html",
    "journal.html",
    "users.html",
    "faq.html",
    "history.html",
]

NAV_START = "<!-- help-nav:start -->"
NAV_END = "<!-- help-nav:end -->"

NAV_CSS = """.help-nav {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px 14px;
  margin: 0 0 18px;
  padding: 9px 12px;
  background: #eef5ff;
  border: 1px solid #c9d9ee;
  border-radius: 6px;
  font-size: 13px;
  line-height: 1.4;
}
.help-nav a {
  color: #2060b0;
  text-decoration: none;
  font-weight: 600;
}
.help-nav a:hover { text-decoration: underline; }
.help-nav .help-nav-disabled { color: #8a94a0; }
.help-nav .help-nav-sep { color: #9aa8b8; }
"""


def _relative(target: str, page: str) -> str:
    start = posixpath.dirname(page) or "."
    return posixpath.relpath(target, start)


def _nav_html(page: str, ordered: list[str]) -> str:
    index = ordered.index(page)
    content_href = _relative("index.html", page)
    if page == "index.html":
        content = f'<a href="{content_href}" aria-current="page">Содержание</a>'
    else:
        content = f'<a href="{content_href}">Содержание</a>'
    if index > 0:
        prev = f'<a href="{_relative(ordered[index - 1], page)}">← Предыдущая</a>'
    else:
        prev = '<span class="help-nav-disabled">← Предыдущая</span>'
    if index + 1 < len(ordered):
        nxt = f'<a href="{_relative(ordered[index + 1], page)}">Следующая →</a>'
    else:
        nxt = '<span class="help-nav-disabled">Следующая →</span>'
    return (
        f"{NAV_START}\n"
        '<nav class="help-nav" aria-label="Навигация по справке">\n'
        f"  {content}\n"
        '  <span class="help-nav-sep">·</span>\n'
        f"  {prev}\n"
        '  <span class="help-nav-sep">·</span>\n'
        f"  {nxt}\n"
        "</nav>\n"
        f"{NAV_END}"
    )


def _inject_head(text: str, prefix: str) -> str:
    links = []
    if 'rel="icon"' not in text:
        links.append(
            f'<link rel="icon" type="image/x-icon" href="{prefix}favicon.ico">'
        )
    if "help-nav.css" not in text:
        links.append(f'<link rel="stylesheet" href="{prefix}help-nav.css">')
    if not links:
        return text
    return text.replace("</head>", "\n".join(links) + "\n</head>", 1)


def _inject_nav(text: str, nav: str) -> str:
    block = re.compile(re.escape(NAV_START) + r".*?" + re.escape(NAV_END), re.S)
    if block.search(text):
        return block.sub(lambda _m: nav, text, count=1)
    match = re.search(r"<body[^>]*>", text, re.I)
    if not match:
        raise SystemExit("help_nav: в странице нет тега <body>")
    return text[:match.end()] + "\n" + nav + text[match.end():]


def _read_preserving_newlines(path: Path) -> tuple[str, str]:
    raw = path.read_text(encoding="utf-8")
    nl = "\r\n" if "\r\n" in raw else "\n"
    return raw.replace("\r\n", "\n"), nl


def _write_preserving_newlines(path: Path, text: str, nl: str) -> None:
    if nl == "\r\n":
        text = text.replace("\n", "\r\n")
    path.write_text(text, encoding="utf-8", newline="")


def inject_help_nav(help_dir: Path, root: Path | None = None) -> None:
    help_dir = Path(help_dir)
    root = Path(root) if root else Path(__file__).resolve().parent.parent
    icon_src = root / "resources" / "icons" / "tmr251.ico"
    if not icon_src.is_file():
        raise SystemExit(f"help_nav: не найдена иконка {icon_src}")
    help_dir.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(icon_src, help_dir / "favicon.ico")
    (help_dir / "help-nav.css").write_text(NAV_CSS, encoding="utf-8", newline="\n")

    existing = {
        p.relative_to(help_dir).as_posix()
        for p in help_dir.rglob("*.html")
    }
    ordered = [page for page in ORDER if page in existing]
    ordered.extend(sorted(existing - set(ordered)))

    for page in ordered:
        path = help_dir / page
        text, nl = _read_preserving_newlines(path)
        prefix = "../" * page.count("/")
        text = _inject_head(text, prefix)
        text = _inject_nav(text, _nav_html(page, ordered))
        _write_preserving_newlines(path, text, nl)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    help_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "build" / "data" / "help"
    inject_help_nav(help_dir, root)
    print(f"Навигация справки обновлена: {help_dir}")
    return 0


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    raise SystemExit(main())
