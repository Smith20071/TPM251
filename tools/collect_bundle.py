import os
import fnmatch
from pathlib import Path

# Директории поиска — строятся относительно расположения скрипта,
# а не относительно текущей рабочей директории
SCRIPT_DIR = Path(__file__).resolve().parent
SEARCH_DIRS = [
    SCRIPT_DIR.parent / 'src',
    SCRIPT_DIR.parent / 'include',
    SCRIPT_DIR.parent / 'lib',
]

# Исключения: директории и файлы
EXCLUDE_DIRS = {'__pycache__', '.git', '.vscode'}
EXCLUDE_FILE_MASKS = ['*.pyc']

# Маски для поиска
FILE_MASKS = ['*.cpp', '*.h']

# Имя выходного файла — рядом со скриптом
OUTPUT_FILE = SCRIPT_DIR / 'collected_files.txt'


def collect_files(output_file):
    all_paths = []

    for directory in SEARCH_DIRS:
        if not directory.exists():
            print(f"  ⚠ директория не существует: {directory}")
            continue

        for mask in FILE_MASKS:
            for path in directory.rglob(mask):
                if not path.is_file():
                    continue
                # Исключаем по имени директории в пути
                if any(part in EXCLUDE_DIRS for part in path.parts):
                    continue
                # Исключаем по маске имени файла (правильное сравнение)
                if any(fnmatch.fnmatch(path.name, pat) for pat in EXCLUDE_FILE_MASKS):
                    continue
                all_paths.append(str(path))

    unique_paths = sorted(set(all_paths))
    print(f"\nНайдено файлов: {len(unique_paths)}")

    if not unique_paths:
        print("ВНИМАНИЕ: не найдено ни одного файла — выходной файл будет пустым!")
        return

    with open(output_file, 'w', encoding='utf-8') as outfile:
        for file_path in unique_paths:
            try:
                p = Path(file_path)
                outfile.write(f"\n--- {p.absolute()} ---\n")
                with open(file_path, 'r', encoding='utf-8', errors='ignore') as infile:
                    outfile.write(infile.read())
                outfile.write("\n" + "-" * 80 + "\n")
            except Exception as e:
                print(f"  ✗ ошибка при обработке {file_path}: {e}")

    # Проверка размера после закрытия
    size = output_file.stat().st_size
    print(f"Записано в {output_file}")
    print(f"Размер выходного файла: {size} байт")


def main():
    print(f"Текущая рабочая директория: {os.getcwd()}")
    print(f"Директория скрипта: {SCRIPT_DIR}")
    print(f"\nПоиск в директориях:")
    for d in SEARCH_DIRS:
        print(f"  {'✓' if d.exists() else '✗'} {d}")
    print(f"\nИсключаем директории: {EXCLUDE_DIRS}")
    print(f"Исключаем файлы: {EXCLUDE_FILE_MASKS}")
    print(f"Маски поиска: {FILE_MASKS}")

    collect_files(OUTPUT_FILE)
    print("\nГотово.")


if __name__ == "__main__":
    main()
