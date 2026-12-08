import os

# Имя файла, куда будет сохранено дерево (создастся в корне проекта)
OUTPUT_FILE = "project_structure.txt"

# Служебные и временные папки, которые нужно игнорировать
IGNORE_DIRS = {
    '.pio', 
    '.git', 
    '.vscode', 
    '__pycache__', 
    'node_modules'
}

# Временные файлы компиляции, которые нужно игнорировать
IGNORE_EXTS = {
    '.o', '.obj', '.d', '.elf', '.bin', '.map'
}

def write_tree(directory, file_obj, prefix=""):
    try:
        # Получаем список элементов и сортируем (папки выше файлов)
        items = sorted(os.listdir(directory), key=lambda x: (not os.path.isdir(os.path.join(directory, x)), x.lower()))
    except PermissionError:
        return

    # Фильтруем список
    filtered_items = []
    for item in items:
        path = os.path.join(directory, item)
        if os.path.isdir(path):
            if item in IGNORE_DIRS:
                continue
        else:
            _, ext = os.path.splitext(item)
            if ext.lower() in IGNORE_EXTS:
                continue
        filtered_items.append(item)

    # Пишем дерево в файл
    for i, item in enumerate(filtered_items):
        path = os.path.join(directory, item)
        is_last = (i == len(filtered_items) - 1)
        
        # Символы для отрисовки ветвей
        connector = "└── " if is_last else "├── "
        
        file_obj.write(f"{prefix}{connector}{item}\n")
        
        # Если это папка — заходим внутрь
        if os.path.isdir(path):
            next_prefix = prefix + ("    " if is_last else "│   ")
            write_tree(path, file_obj, next_prefix)

if __name__ == "__main__":
    # Корень проекта — это родительская папка от того места, где лежит tree.py
    script_dir = os.path.dirname(os.path.abspath(__file__))
    project_root = os.path.dirname(script_dir)
    project_name = os.path.basename(project_root)
    
    # Выходной файл пишем в корень проекта
    output_path = os.path.join(project_root, OUTPUT_FILE)
    
    # Открываем файл для записи
    with open(output_path, "w", encoding="utf-8") as f:
        f.write(f"{project_name}/\n")
        # Обходим дерево, передавая относительный путь от корня
        write_tree(project_root, f)
        
    print(f"Готово! Структура проекта сохранена в файл: {output_path}")