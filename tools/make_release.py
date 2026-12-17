#!/usr/bin/env python3
"""Подготовка папки релиза HeatControl для публикации на Яндекс.Диске.

Создаёт release/<версия>/HeatControl.exe и update.json.
Версия берётся из include/Version.h, размер и SHA-256 считаются по exe.
Список изменений — из файла заметок (по пункту на строку) и/или --changes.
Скрипт ничего не загружает в интернет.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path


def read_version(root: Path) -> str:
    path = root / "include" / "Version.h"
    text = path.read_text(encoding="utf-8")
    m = re.search(r'kAppVersion\s*=\s*"([^"]+)"', text)
    if not m:
        raise SystemExit(f"Не найдена kAppVersion в {path}")
    version = m.group(1)
    if not re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", version):
        raise SystemExit(f"Неверная версия в Version.h: {version!r} (нужно X.Y.Z)")
    return version


def read_changes(notes: Path | None, extra: list[str], version: str) -> list[str]:
    changes: list[str] = []
    if notes is not None:
        if not notes.is_file():
            raise SystemExit(f"Файл заметок не найден: {notes}")
        for raw in notes.read_text(encoding="utf-8-sig").splitlines():
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            for prefix in ("- ", "— ", "• ", "* "):
                if line.startswith(prefix):
                    line = line[len(prefix):].strip()
                    break
            if line:
                changes.append(line)
    for text in extra:
        line = text.strip()
        if line:
            changes.append(line)
    if not changes:
        raise SystemExit(
            f"Список изменений пуст. Создайте tools/release_notes/{version}.txt "
            "(по пункту на строку) или передайте --changes \"текст\"."
        )
    return changes


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    parser = argparse.ArgumentParser(
        description="Собрать папку релиза HeatControl с update.json")
    parser.add_argument("--exe", default=None,
                        help="исходный exe (по умолчанию build/HeatControl.exe)")
    parser.add_argument("--notes", default=None,
                        help="файл с пунктами изменений (по строке на пункт)")
    parser.add_argument("--changes", action="append", default=[],
                        help="добавить пункт изменений (можно повторять)")
    parser.add_argument("--out", default=None,
                        help="папка для релизов (по умолчанию release)")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent.parent
    version = read_version(root)
    exe_src = Path(args.exe) if args.exe else root / "build" / "HeatControl.exe"
    if not exe_src.is_absolute():
        exe_src = (root / exe_src).resolve()
    if not exe_src.is_file():
        raise SystemExit(f"Не найден exe: {exe_src}")
    if exe_src.suffix.lower() != ".exe":
        raise SystemExit(f"Ожидался exe-файл: {exe_src}")

    notes = Path(args.notes) if args.notes else None
    if notes is None and not args.changes:
        default_notes = root / "tools" / "release_notes" / f"{version}.txt"
        if default_notes.is_file():
            notes = default_notes
    elif notes is not None and not notes.is_absolute():
        notes = (root / notes).resolve()

    changes = read_changes(notes, args.changes, version)
    size = exe_src.stat().st_size
    if size <= 0:
        raise SystemExit(f"Пустой exe: {exe_src}")
    digest = sha256_file(exe_src)

    out_root = Path(args.out) if args.out else root / "release"
    if not out_root.is_absolute():
        out_root = (root / out_root).resolve()
    out_dir = out_root / version
    out_dir.mkdir(parents=True, exist_ok=True)

    exe_dst = out_dir / exe_src.name
    shutil.copyfile(exe_src, exe_dst)
    if exe_dst.stat().st_size != size or sha256_file(exe_dst) != digest:
        raise SystemExit("Ошибка копирования exe в папку релиза (размер/хеш не совпали)")

    manifest = {
        "version": version,
        "exe": exe_dst.name,
        "size": size,
        "sha256": digest,
        "changes": changes,
    }
    manifest_path = out_dir / "update.json"
    manifest_path.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8", newline="\n")

    print(f"Релиз {version}: {out_dir}")
    print(f"  {exe_dst.name}: {size} байт")
    print(f"  sha256: {digest}")
    print(f"  изменений: {len(changes)}")
    print("Загрузите эту папку целиком в публичную папку HeatControl на Яндекс.Диске.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
