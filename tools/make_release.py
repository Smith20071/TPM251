#!/usr/bin/env python3
"""Подготовка релиза HeatControl: старый формат для Яндекса и новый репозиторий.

Создаёт release/<версия>/HeatControl.exe, help.zip, resources.zip и update.json,
установочный архив release/HeatControl-<версия>.zip и (если установлен Inno
Setup 6) установщик release/HeatControl_Setup_<версия>.exe для новых
пользователей. Базы данных в комплектах нет; help, sounds и seed внутри.
Дополнительно собирает новый репозиторий release/updates/:
  update.json                      — манифест формата 2 (единый пакет)
  <версия>/HeatControl-update-<версия>.zip
      — manifest update.json + HeatControl.exe + help.zip + resources.zip.
Старый release/<версия>/ остаётся для переходной публикации на Яндекс.Диске.
В установочный архив и установщик попадает один и тот же README из
installer/READ_ME.txt (в начале — логин и пароль для первого входа).
Версия берётся из include/Version.h, размер и SHA-256 считаются по файлам.
В update.json пишется накопительная история изменений: по одному элементу
на версию (сверху новая), из всех tools/release_notes/<версия>.txt по
текущую включительно. --notes заменяет заметки текущей версии, --changes
добавляет пункты к ним.
Скрипт ничего не загружает в интернет.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

try:
    from make_history import generate_history
except ImportError:
    generate_history = None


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


def read_build_number(root: Path) -> int:
    path = root / "include" / "BuildNumber.h"
    if not path.is_file():
        return 0
    m = re.search(r"kBuildNumber\s*=\s*(\d+)", path.read_text(encoding="utf-8"))
    return int(m.group(1)) if m else 0


def parse_note_version(name: str) -> tuple[int, int, int] | None:
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", name)
    if not m:
        return None
    return int(m.group(1)), int(m.group(2)), int(m.group(3))


def read_note_lines(notes: Path) -> list[str]:
    lines: list[str] = []
    for raw in notes.read_text(encoding="utf-8-sig").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.lower().startswith("дата:"):
            continue
        for prefix in ("- ", "— ", "• ", "* "):
            if line.startswith(prefix):
                line = line[len(prefix):].strip()
                break
        if line:
            lines.append(line)
    return lines


def format_version_block(version: str, lines: list[str]) -> str:
    """Один элемент update.json — версия и все её пункты.

    В старой версии парсера предел один строки — 4000 байт; один блок
    версии обычно намного меньше. Не дробим блок на части, чтобы не терять
    заголовок версии при показе старой программой обновления.
    """
    text = "\n".join([f"Версия {version}"] + [f"- {line}" for line in lines])
    if len(text.encode("utf-8")) > 4000:
        raise SystemExit(
            f"Заметки версии {version} не помещаются в один пункт истории "
            "(больше 4000 байт в UTF-8). Сократите формулировки.")
    return text


def collect_changelog(root: Path, version: str, notes: Path | None,
                      extra: list[str]) -> list[str]:
    """Собрать накопительную историю: новая версия первой.

    Берутся все tools/release_notes/*.txt с версией не старше текущей.
    Так пользователь, обновившийся, например, с 0.4.20 на 0.4.27, увидит
    не только 0.4.27, но и все промежуточные выпуски. Каждый элемент —
    один блок «Версия X» + пункты; старый парсер (до 0.4.27) принимает
    такой массив из 28 коротких строк, потому что элементов меньше 100.
    """
    current_key = parse_note_version(version)
    if current_key is None:
        raise SystemExit(f"Неверная версия для истории: {version!r}")

    current_lines: list[str] = []
    if notes is not None:
        if not notes.is_file():
            raise SystemExit(f"Файл заметок не найден: {notes}")
        current_lines = read_note_lines(notes)
    else:
        default_notes = root / "tools" / "release_notes" / f"{version}.txt"
        if default_notes.is_file():
            current_lines = read_note_lines(default_notes)
    for text in extra:
        line = text.strip()
        if line:
            current_lines.append(line)
    if not current_lines:
        raise SystemExit(
            f"Заметки текущей версии пусты. Создайте "
            f"tools/release_notes/{version}.txt (по пункту на строку) "
            "или передайте --changes \"текст\"."
        )

    entries = [format_version_block(version, current_lines)]
    older: list[tuple[tuple[int, int, int], list[str]]] = []
    notes_dir = root / "tools" / "release_notes"
    for path in notes_dir.glob("*.txt"):
        key = parse_note_version(path.stem)
        if key is None or key >= current_key:
            continue
        lines = read_note_lines(path)
        if lines:
            older.append((key, lines))
    older.sort(key=lambda item: item[0], reverse=True)
    for key, lines in older:
        entries.append(format_version_block(".".join(map(str, key)), lines))
    return entries


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def write_zip_entries(entries: list[tuple[Path, str]], zip_path: Path,
                      text_entries: dict[str, str] | None = None) -> None:
    """Записать файлы и необязательные текстовые записи в ZIP детерминированно."""
    tmp = zip_path.with_name(zip_path.name + ".tmp")
    if tmp.exists():
        tmp.unlink()
    try:
        with zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_DEFLATED,
                             compresslevel=9) as zf:
            for p, arc in entries:
                zi = zipfile.ZipInfo(arc, date_time=(2020, 1, 1, 0, 0, 0))
                zi.compress_type = zipfile.ZIP_DEFLATED
                zi.external_attr = 0o644 << 16
                with p.open("rb") as src, zf.open(zi, "w") as dst:
                    shutil.copyfileobj(src, dst)
            for arc, text in (text_entries or {}).items():
                zi = zipfile.ZipInfo(arc, date_time=(2020, 1, 1, 0, 0, 0))
                zi.compress_type = zipfile.ZIP_DEFLATED
                zi.external_attr = 0o644 << 16
                zf.writestr(zi, text.encode("utf-8-sig"))
        with zipfile.ZipFile(tmp, "r") as zf:
            if zf.testzip() is not None:
                raise SystemExit(f"Проверка собранного архива не прошла: {zip_path.name}")
        tmp.replace(zip_path)
    finally:
        if tmp.exists():
            tmp.unlink()


def build_help_zip(help_dir: Path, zip_path: Path) -> tuple[int, int]:
    """Упаковать справку с сохранением структуры подпапок. -> (файлов, байт)."""
    if not help_dir.is_dir():
        raise SystemExit(f"Не найдена папка справки: {help_dir}")
    files = sorted(p for p in help_dir.rglob("*") if p.is_file())
    if not files or not (help_dir / "index.html").is_file():
        raise SystemExit(f"В папке справки нет index.html: {help_dir}")
    total = sum(p.stat().st_size for p in files)
    tmp = zip_path.with_name(zip_path.name + ".tmp")
    if tmp.exists():
        tmp.unlink()
    try:
        with zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_DEFLATED,
                             compresslevel=9) as zf:
            for p in files:
                arc = p.relative_to(help_dir).as_posix()
                zi = zipfile.ZipInfo(arc, date_time=(2020, 1, 1, 0, 0, 0))
                zi.compress_type = zipfile.ZIP_DEFLATED
                zi.external_attr = 0o644 << 16
                with p.open("rb") as src, zf.open(zi, "w") as dst:
                    shutil.copyfileobj(src, dst)
        with zipfile.ZipFile(tmp, "r") as zf:
            if zf.testzip() is not None:
                raise SystemExit("Проверка собранного help.zip не прошла")
        tmp.replace(zip_path)
    finally:
        if tmp.exists():
            tmp.unlink()
    return len(files), total


SEED_FILES = (
    "materials.csv", "modes.csv", "cooling.csv", "templates.csv",
    "template_steps.csv", "cards.csv", "points.csv", "zones.csv",
)


def build_resources_zip(data_dir: Path, help_dir: Path,
                        zip_path: Path) -> tuple[int, int]:
    """resources.zip: help/ + sounds/ + seed/ относительно data."""
    dirs = [("help", help_dir), ("sounds", data_dir / "sounds"),
            ("seed", data_dir / "seed")]
    entries: list[tuple[Path, str]] = []
    total = 0
    for arc_root, folder in dirs:
        if not folder.is_dir():
            raise SystemExit(f"Не найдена папка ресурсов: {folder}")
        for p in sorted(folder.rglob("*")):
            if p.is_file():
                entries.append((p, arc_root + "/" +
                                p.relative_to(folder).as_posix()))
                total += p.stat().st_size
    arcs = {arc for _, arc in entries}
    required = {"help/index.html", "sounds/finish.wav", "sounds/error.wav"}
    required |= {"seed/" + name for name in SEED_FILES}
    missing = sorted(required - arcs)
    if missing:
        raise SystemExit("В ресурсах не хватает файлов: " + ", ".join(missing))
    write_zip_entries(entries, zip_path)
    return len(entries), total


def read_install_readme(root: Path) -> str:
    """Памятка для установочного архива — тот же файл, что кладёт установщик."""
    path = root / "installer" / "READ_ME.txt"
    if not path.is_file():
        raise SystemExit(f"Не найден README установщика: {path}")
    text = path.read_text(encoding="utf-8-sig")
    if not text.strip():
        raise SystemExit(f"Пустой README установщика: {path}")
    # В установочном ZIP текст лежит в UTF-8 с BOM (его добавит write_zip_entries);
    # переводы строк для Блокнота — CRLF.
    return text.replace("\r\n", "\n").replace("\r", "\n").replace("\n", "\r\n")


def build_install_zip(out_path: Path, exe_src: Path, data_dir: Path,
                      help_dir: Path, readme_text: str,
                      history_path: Path | None = None) -> int:
    """Установочный архив для нового пользователя: без базы данных."""
    entries: list[tuple[Path, str]] = [
        (exe_src, "HeatControl/HeatControl.exe"),
    ]
    dirs = [("data/help", help_dir), ("data/sounds", data_dir / "sounds"),
            ("data/seed", data_dir / "seed")]
    for arc_root, folder in dirs:
        if not folder.is_dir():
            raise SystemExit(f"Не найдена папка для установочного архива: {folder}")
        for p in sorted(folder.rglob("*")):
            if p.is_file():
                entries.append((p, "HeatControl/" + arc_root + "/" +
                                p.relative_to(folder).as_posix()))
    text_entries = {"HeatControl/READ_ME.txt": readme_text}
    if history_path and history_path.is_file():
        text_entries["HeatControl/history.txt"] = history_path.read_text(
            encoding="utf-8-sig").replace("\r\n", "\n").replace("\r", "\n").replace("\n", "\r\n")
    write_zip_entries(entries, out_path, text_entries)
    return len(entries)


def find_iscc(root: Path, explicit: str | None) -> Path | None:
    """Найти ISCC.exe (Inno Setup 6): --iscc, окружение, PATH, типовые места."""
    candidates: list[Path] = []
    if explicit:
        candidates.append(Path(explicit))
    env = os.environ.get("INNO_SETUP_ISCC")
    if env:
        candidates.append(Path(env))
    on_path = shutil.which("ISCC.exe") or shutil.which("iscc")
    if on_path:
        candidates.append(Path(on_path))
    local = os.environ.get("LOCALAPPDATA")
    if local:
        candidates.append(Path(local) / "Programs" / "Inno Setup 6" / "ISCC.exe")
    candidates += [
        Path(r"C:\Program Files (x86)\Inno Setup 6\ISCC.exe"),
        Path(r"C:\Program Files\Inno Setup 6\ISCC.exe"),
    ]
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return None


def build_setup_exe(root: Path, out_root: Path, version: str,
                    iscc: Path) -> Path:
    """Собрать release/HeatControl_Setup_<версия>.exe через ISCC."""
    script = root / "installer" / "HeatControl.iss"
    if not script.is_file():
        raise SystemExit(f"Не найден скрипт установщика: {script}")
    setup_path = out_root / f"HeatControl_Setup_{version}.exe"
    cmd = [
        str(iscc), "/Q", f"/DAppVersion={version}",
        f"/O{out_root}", f"/FHeatControl_Setup_{version}", str(script),
    ]
    res = subprocess.run(cmd, cwd=root, capture_output=True, text=True,
                         errors="replace")
    if res.returncode != 0:
        raise SystemExit(
            "ISCC не собрал установщик:\n" + (res.stdout or "") + (res.stderr or ""))
    if not setup_path.is_file():
        raise SystemExit(f"ISCC завершился, но файл не найден: {setup_path}")
    return setup_path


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
    parser.add_argument("--help-dir", default=None,
                        help="папка справки (по умолчанию <data-dir>/help)")
    parser.add_argument("--data-dir", default=None,
                        help="папка ресурсов data (по умолчанию build/data)")
    parser.add_argument("--iscc", default=None,
                        help="путь к ISCC.exe (по умолчанию ищется Inno Setup 6)")
    parser.add_argument("--no-setup", action="store_true",
                        help="не собирать установщик Inno Setup")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent.parent
    version = read_version(root)
    readme_text = read_install_readme(root)
    exe_src = Path(args.exe) if args.exe else root / "build" / "HeatControl.exe"
    if not exe_src.is_absolute():
        exe_src = (root / exe_src).resolve()
    if not exe_src.is_file():
        raise SystemExit(f"Не найден exe: {exe_src}")
    if exe_src.suffix.lower() != ".exe":
        raise SystemExit(f"Ожидался exe-файл: {exe_src}")

    data_dir = Path(args.data_dir) if args.data_dir else root / "build" / "data"
    if not data_dir.is_absolute():
        data_dir = (root / data_dir).resolve()
    help_dir = Path(args.help_dir) if args.help_dir else data_dir / "help"
    if not help_dir.is_absolute():
        help_dir = (root / help_dir).resolve()

    # История изменений — единый источник tools/release_notes/*.txt:
    # HTML-страница справки + history.txt рядом с README и в комплектах.
    if generate_history is not None:
        generate_history(root, help_dir, [root / "history.txt"])
    history_txt = root / "history.txt"

    notes = Path(args.notes) if args.notes else None
    if notes is not None and not notes.is_absolute():
        notes = (root / notes).resolve()

    changes = collect_changelog(root, version, notes, args.changes)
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

    help_dst = out_dir / "help.zip"
    help_files, help_raw_bytes = build_help_zip(help_dir, help_dst)
    help_size = help_dst.stat().st_size
    help_digest = sha256_file(help_dst)

    resources_dst = out_dir / "resources.zip"
    resources_files, resources_raw_bytes = build_resources_zip(
        data_dir, help_dir, resources_dst)
    resources_size = resources_dst.stat().st_size
    resources_digest = sha256_file(resources_dst)

    build_number = read_build_number(root)
    manifest = {
        "version": version,
        "build": build_number,
        "exe": exe_dst.name,
        "size": size,
        "sha256": digest,
        "help": {
            "file": help_dst.name,
            "size": help_size,
            "sha256": help_digest,
        },
        "resources": {
            "file": resources_dst.name,
            "size": resources_size,
            "sha256": resources_digest,
        },
        "changes": changes,
    }
    manifest_path = out_dir / "update.json"
    manifest_path.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8", newline="\n")

    # Новый формат: один ZIP-пакет на релиз. Внутри — полный старый манифест
    # и те же три полезных файла. Внешний update.json — только указатель.
    updates_root = out_root / "updates"
    package_dir = updates_root / version
    package_dir.mkdir(parents=True, exist_ok=True)
    package_path = package_dir / f"HeatControl-update-{version}.zip"
    write_zip_entries(
        [
            (manifest_path, "update.json"),
            (exe_dst, exe_dst.name),
            (help_dst, help_dst.name),
            (resources_dst, resources_dst.name),
        ],
        package_path,
    )
    package_size = package_path.stat().st_size
    package_digest = sha256_file(package_path)
    package_manifest = {
        "format": 2,
        "version": version,
        "build": build_number,
        "package": {
            "file": package_path.name,
            "size": package_size,
            "sha256": package_digest,
        },
        "changes": changes,
    }
    (updates_root / "update.json").write_text(
        json.dumps(package_manifest, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8", newline="\n")

    install_zip = out_root / f"HeatControl-{version}.zip"
    install_files = build_install_zip(install_zip, exe_src, data_dir, help_dir,
                                      readme_text, history_txt)

    setup_path: Path | None = None
    setup_note = ""
    default_sources = (
        exe_src.resolve() == (root / "build" / "HeatControl.exe").resolve()
        and data_dir.resolve() == (root / "build" / "data").resolve()
        and help_dir.resolve() == (data_dir / "help").resolve())
    if args.no_setup:
        setup_note = "Установщик: пропущен (--no-setup)"
    elif not default_sources:
        setup_note = ("Установщик: пропущен — скрипт installer/HeatControl.iss "
                      "использует build/HeatControl.exe и build/data")
    else:
        iscc = find_iscc(root, args.iscc)
        if iscc is None:
            setup_note = ("Установщик: не найден Inno Setup 6 (ISCC.exe) — "
                          "передайте --iscc или установите Inno Setup")
        else:
            setup_path = build_setup_exe(root, out_root, version, iscc)

    if setup_path is not None:
        # Установщик кладём в ту же папку версии, что и пакет обновления:
        # пользователь может скачать его прямо из /updates/<версия>/.
        setup_in_version = package_dir / setup_path.name
        if setup_in_version.resolve() != setup_path.resolve():
            shutil.copyfile(setup_path, setup_in_version)

    try:
        from make_site import build_site
        site_index = build_site(root, updates_root, out_root / "site")
    except Exception as e:
        raise SystemExit(f"Не удалось собрать сайт: {e}")

    print(f"Релиз {version}: {out_dir}")
    print(f"  {exe_dst.name}: {size} байт")
    print(f"  sha256: {digest}")
    print(f"  {help_dst.name}: {help_size} байт ({help_files} файлов, {help_raw_bytes} байт до сжатия)")
    print(f"  sha256 help.zip: {help_digest}")
    print(f"  {resources_dst.name}: {resources_size} байт ({resources_files} файлов, {resources_raw_bytes} байт до сжатия)")
    print(f"  sha256 resources.zip: {resources_digest}")
    print(f"  Новый репозиторий: {updates_root}")
    print(f"  Пакет обновления: {package_path} ({package_size} байт)")
    print(f"  sha256 пакета: {package_digest}")
    print(f"  Установочный архив: {install_zip} ({install_files} файлов + READ_ME.txt)")
    if setup_path is not None:
        print(f"  Установщик Inno Setup: {setup_path} ({setup_path.stat().st_size} байт)")
        print(f"  sha256 установщика: {sha256_file(setup_path)}")
    elif setup_note:
        print(f"  {setup_note}")
    print(f"  версий в истории изменений: {len(changes)}")
    print(f"  Сайт: {site_index}")
    print("Старый формат (release/<версия>/) — для переходной публикации на Яндекс.Диске.")
    print("Новый формат (release/updates/) — для hc.cnclink.ru/updates/.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
