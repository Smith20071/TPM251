"""Сборка справочников HeatControl v2 из четырёх исходных xlsx.

Читает исходники из doc/Справочники:
    ТРМ251_режимы_v2.xlsx, Точки_отпуска_справочник_v2.xlsx,
    Карты_обработки_v4.xlsx, Запрещённые_зоны_отпуска_v3.xlsx

Пишет в doc/Справочники/v2:
    Справочники_v2.xlsx  — 9 листов (8 таблиц + отчёт изменений)
    materials.csv, modes.csv, cooling.csv, templates.csv, template_steps.csv,
    cards.csv, points.csv, zones.csv — для импорта в программу

Заложенные решения:
  * цементация исключена полностью (печь не выполняет такие операции);
  * операция «Отпуск» без уточнения разнесена по низкому/среднему/высокому;
  * добавлены 7 шаблонов отпуска с заданными температурами;
  * исправлены битые диапазоны температур;
  * закрыты 6 открытых диапазонов HRC;
  * «(повтор)» в третьем шаге заменён ссылкой на шаблон второго шага;
  * названия марок без префикса «Сталь »;
  * ГОСТ и группа хранятся только в materials, из остальных таблиц убраны.
"""
import csv
import os
import re
import sys

import openpyxl
from openpyxl.styles import Font
from openpyxl.utils import get_column_letter

SRC = r"F:\Project\_Electronics\TPM251\doc\Справочники"
OUT = os.path.join(SRC, "v2")

F_MODES = os.path.join(SRC, "ТРМ251_режимы_v2.xlsx")
F_POINTS = os.path.join(SRC, "Точки_отпуска_справочник_v2.xlsx")
F_CARDS = os.path.join(SRC, "Карты_обработки_v4.xlsx")
F_ZONES = os.path.join(SRC, "Запрещённые_зоны_отпуска_v3.xlsx")

RANGE_RE = re.compile(r"(\d+)\s*[–-]\s*(\d+)")

LEGACY_TEMPER = {
    "20": "низкий", "20Х13": "низкий", "30Х13": "средний", "ШХ15": "низкий",
    "У8": "низкий", "9ХС": "низкий", "ХВГ": "низкий", "5ХНМ": "высокий",
}

NEW_TEMPER = [
    ("40",    "Отпуск (низкий)",  "Отпуск низкий 40",     200, 48, 52),
    ("50",    "Отпуск (низкий)",  "Отпуск низкий 50",     200, 51, 55),
    ("60",    "Отпуск (низкий)",  "Отпуск низкий 60",     200, 54, 58),
    ("40Х",   "Отпуск (средний)", "Отпуск средний 40Х",   470, 36, 40),
    ("30Х13", "Отпуск (средний)", "Отпуск средний 30Х13", 475, 44, 48),
    ("20Х13", "Отпуск (высокий)", "Отпуск высокий 20Х13", 600, 27, 31),
    ("40Х13", "Отпуск (высокий)", "Отпуск высокий 40Х13", 630, 25, 29),
]

FIXES = {
    "Закалка Р6М5 в масле":      {"temp": 1230, "min": 1220, "max": 1240},
    "Закалка Р18 в масле":       {"temp": 1280, "min": 1270, "max": 1290},
    "Закалка 12ХН3А в масле":    {"min": 850, "max": 870},
    "Отжиг изотермический ШХ15": {"min": 780, "max": 800},
    "Отпуск 5ХНМ":               {"min": 540, "max": 560},
}

# закрытие открытых диапазонов HRC
HRC_FIX = {
    "Отпуск низкий 18ХГТ": 62,
    "Отпуск низкий 12ХН3А": 63,
    "Отпуск низкий У10": 64,
    "Отпуск низкий У12": 65,
    "Отпуск ХВГ": 64,
    "Отпуск 5ХНМ": 42,
}

MODE_ORDER = [
    "Нормализация",
    "Отжиг (полный)",
    "Отжиг (изотермический)",
    "Закалка",
    "Закалка (ступенчатая)",
    "Отпуск (низкий)",
    "Отпуск (средний)",
    "Отпуск (высокий)",
    "Отпуск (трёхкратный)",
]
COOLING_ORDER = ["Воздух", "Масло", "Вода", "С печью", "Селитра"]


def read_rows(path, sheet=None):
    wb = openpyxl.load_workbook(path, read_only=True, data_only=True)
    ws = wb[sheet] if sheet else wb.worksheets[0]
    out = []
    for row in ws.iter_rows(values_only=True):
        if row is None:
            continue
        vals = [("" if c is None else str(c).strip()) for c in row]
        if not any(vals):
            continue
        out.append(vals)
    wb.close()
    return out


def norm_material(s):
    s = (s or "").strip()
    if s.lower().startswith("сталь "):
        s = s[6:].strip()
    return s


def to_int(s, default=0):
    s = (s or "").strip().replace(",", ".")
    if not s:
        return default
    try:
        return int(round(float(s)))
    except ValueError:
        return default


def to_float(s):
    s = (s or "").strip().replace(",", ".")
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def parse_range(text):
    m = RANGE_RE.search(text or "")
    return (int(m.group(1)), int(m.group(2))) if m else None


# ============================================================
def build_templates(report):
    rows = read_rows(F_MODES)
    hdr = rows[0]
    col = {n: i for i, n in enumerate(hdr)}
    templates = []

    for r in rows[1:]:
        name = r[col["Имя шаблона"]]
        material = norm_material(r[col["Марка стали"]])
        mode = r[col["Операция"]]

        if mode == "Отпуск":
            kind = LEGACY_TEMPER.get(material)
            if not kind:
                print(f"!! нет классификации для «Отпуск {material}»")
                continue
            mode = f"Отпуск ({kind})"
            report.append(["Шаблон", name, "режим", "Отпуск", mode,
                           "легаси-строка разнесена по типу отпуска"])

        steps = []
        for n in range(1, 6):
            temp = to_int(r[col[f"Темп {n}, °C"]])
            if temp <= 0:
                continue
            steps.append({
                "number":     n,
                "temp":       temp,
                "min_rate":   to_int(r[col[f"Мин. выход {n}, мин"]]),
                "coeff_rate": to_float(r[col[f"Коэф выхода {n}, мин/мм"]]),
                "min_hold":   to_int(r[col[f"Мин. выдержка {n}, мин"]]),
                "coeff_hold": to_float(r[col[f"Коэф выдержки {n}, мин/мм"]]),
            })

        t = {
            "name": name, "material": material, "mode": mode,
            "cooling": r[col["Среда охлаждения"]],
            "hrc_min": to_int(r[col["Ожидаемая HRC мин"]]),
            "hrc_max": to_int(r[col["Ожидаемая HRC макс"]]),
            "sign": " ".join(r[col["Признак твёрдости"]].split()),
            "notes": r[col["Примечание"]],
            "steps": steps,
        }

        fix = FIXES.get(name)
        if fix:
            before = f"T={steps[0]['temp'] if steps else '-'}, {t['notes'][-30:]}"
            if "temp" in fix and steps:
                steps[0]["temp"] = fix["temp"]
            if "min" in fix and "max" in fix:
                if steps:
                    note = f"T={steps[0]['temp']} °C, диапазон {fix['min']}-{fix['max']} °C"
                    t["notes"] = re.sub(r"(\d+)\s*[–-]\s*(\d+)\s*°C",
                                        f"{fix['min']}–{fix['max']} °C", t["notes"], count=1)
                    if note not in t["notes"]:
                        t["notes"] = note
            report.append(["Шаблон", name, "температура/диапазон", before,
                           t["notes"], "исправлен битый диапазон"])

        if name in HRC_FIX and not t["hrc_max"]:
            old = f"{t['hrc_min']}–"
            t["hrc_max"] = HRC_FIX[name]
            report.append(["Шаблон", name, "HRC макс", old,
                           f"{t['hrc_min']}–{t['hrc_max']}", "закрыт открытый диапазон HRC"])

        templates.append(t)

    donors = {}
    for t in templates:
        donors.setdefault(t["mode"], t)

    for material, mode, name, temp, hrc_min, hrc_max in NEW_TEMPER:
        donor = donors[mode]
        src = donor["steps"][0]
        templates.append({
            "name": name, "material": material, "mode": mode, "cooling": "Воздух",
            "hrc_min": hrc_min, "hrc_max": hrc_max, "sign": "",
            "notes": f"Добавлен при сборке справочника: {mode.lower()}, {temp} °C",
            "steps": [{
                "number": 1, "temp": temp,
                "min_rate": src["min_rate"], "coeff_rate": src["coeff_rate"],
                "min_hold": src["min_hold"], "coeff_hold": src["coeff_hold"],
            }],
        })
        report.append(["Шаблон", name, "новый", "—",
                       f"{mode}, {temp} °C, HRC {hrc_min}-{hrc_max}",
                       "добавлен шаблон отпуска"])

    return templates


def build_cards(templates, report):
    tpl_names = {t["name"] for t in templates}
    rows = read_rows(F_CARDS)
    hdr = rows[0]
    col = {n: i for i, n in enumerate(hdr)}
    step_cols = [c for c in hdr if c.startswith("Шаг")]

    cards = []
    for r in rows[1:]:
        steps = [r[col[c]] for c in step_cols if r[col[c]]]

        if any(s.lower().startswith("цементация") for s in steps):
            report.append(["Карта", r[col["Название карты"]], "исключена",
                           ", ".join(steps), "—",
                           "цементация: печь не выполняет такие операции"])
            continue

        fixed = []
        for s in steps:
            if s.endswith("(повтор)") and fixed:
                report.append(["Карта", r[col["Название карты"]], "шаг",
                               s, fixed[-1], "повтор заменён ссылкой на предыдущий шаг"])
                fixed.append(fixed[-1])
            else:
                fixed.append(s)

        for s in fixed:
            if s not in tpl_names:
                report.append(["Карта", r[col["Название карты"]], "ошибка",
                               s, "—", "шаблон не найден"])

        cards.append({
            "name": r[col["Название карты"]],
            "material": norm_material(r[col["Материал"]]),
            "hrc_min": to_int(r[col["Целевая HRC мин"]]),
            "hrc_max": to_int(r[col["Целевая HRC макс"]]),
            "sign": r[col["Признак цели"]],
            "steps": fixed,
            "transition": r[col["Переход"]],
            "notes": "",
        })
    return cards


def build_points():
    rows = read_rows(F_POINTS)
    hdr = rows[0]
    col = {n: i for i, n in enumerate(hdr)}
    points = []
    for r in rows[1:]:
        mat = norm_material(r[col["Марка стали"]])
        mode = r[col["Режим"]]
        temp = to_int(r[col["Температура, °C"]])
        if not mat or not mode or temp <= 0:
            continue
        points.append({
            "material": mat, "mode": mode, "temp": temp,
            "hrc": to_float(r[col["HRC (расч.)"]]),
            "hrc_min": to_int(r[col["HRC мин"]]),
            "hrc_max": to_int(r[col["HRC макс"]]),
            "hold": to_float(r[col["Выдержка отпуска, ч"]]),
            "section": to_int(r[col["Сечение образца, мм"]]),
            "quench": r[col["Среда закалки (условия точки)"]],
            "source": r[col["Источник"]],
            "status": r[col["status"]],
            "notes": r[col["Примечание"]],
        })
    points.sort(key=lambda p: (p["material"], p["mode"], p["temp"]))
    return points


def build_zones():
    wb = openpyxl.load_workbook(F_ZONES, read_only=True, data_only=True)
    zones = []
    for sheet in wb.sheetnames:
        ws = wb[sheet]
        rr = [[("" if c is None else str(c).strip()) for c in r]
              for r in ws.iter_rows(values_only=True)]
        rr = [r for r in rr if any(r)]
        if not rr:
            continue
        h = rr[0]
        for r in rr[1:]:
            d = dict(zip(h, r))
            mat = norm_material(d.get("Марка стали", ""))
            rng = parse_range(d.get("Диапазон, °C", "") or d.get("Зона, °C", ""))
            if not mat or not rng:
                continue
            zones.append({
                "material": mat,
                "t_from": rng[0], "t_to": rng[1],
                "kind": d.get("Тип запрета", "") or d.get("Статус", ""),
                "action": d.get("Действие генератора", "") or d.get("Где теперь живёт правило", ""),
                "trust": d.get("Достоверность", ""),
                "source": d.get("Источник", ""),
                "notes": d.get("Примечание", ""),
            })
    wb.close()
    zones.sort(key=lambda z: (z["material"], z["t_from"]))
    return zones


def build_references(templates, cards, points):
    materials = {}

    def add(mat, gost, group):
        if not mat:
            return
        cur = materials.setdefault(mat, {"gost": "", "group": ""})
        if not cur["gost"] and gost:
            cur["gost"] = gost
        if not cur["group"] and group:
            cur["group"] = group

    for t in templates:
        add(t["material"], "", "")
    for c in cards:
        add(c["material"], "", "")
    for p in points:
        add(p["material"], p.get("gost", ""), "")

    # ГОСТ и группа — из исходных таблиц
    rows = read_rows(F_MODES)
    hdr = rows[0]
    col = {n: i for i, n in enumerate(hdr)}
    for r in rows[1:]:
        add(norm_material(r[col["Марка стали"]]), r[col["ГОСТ"]], r[col["Группа"]])

    rows = read_rows(F_CARDS)
    hdr = rows[0]
    col = {n: i for i, n in enumerate(hdr)}
    for r in rows[1:]:
        add(norm_material(r[col["Материал"]]), r[col["ГОСТ"]], r[col["Группа"]])

    modes = {}
    for t in templates:
        modes.setdefault(t["mode"], 1 if t["mode"].startswith("Отпуск") else 0)
    coolings = sorted({t["cooling"] for t in templates if t["cooling"]},
                      key=lambda c: (COOLING_ORDER.index(c) if c in COOLING_ORDER else 99, c))
    return materials, modes, coolings


# ============================================================
def main():
    os.makedirs(OUT, exist_ok=True)
    report = []

    templates = build_templates(report)
    cards = build_cards(templates, report)
    points = build_points()
    zones = build_zones()
    materials, modes, coolings = build_references(templates, cards, points)

    mode_list = sorted(modes, key=lambda m: (MODE_ORDER.index(m) if m in MODE_ORDER else 99, m))

    tpl_rows = [[t["name"], t["material"], t["mode"], t["cooling"],
                 t["hrc_min"] or "", t["hrc_max"] or "", t["sign"], t["notes"]]
                for t in sorted(templates, key=lambda x: (x["material"], x["name"]))]

    step_rows = []
    for t in sorted(templates, key=lambda x: (x["material"], x["name"])):
        for s in t["steps"]:
            step_rows.append([t["name"], s["number"], s["temp"], s["min_rate"],
                              s["coeff_rate"], s["min_hold"], s["coeff_hold"]])

    card_rows = [[c["name"], c["material"], c["hrc_min"] or "", c["hrc_max"] or "",
                  c["sign"], c["steps"][0] if len(c["steps"]) > 0 else "",
                  c["steps"][1] if len(c["steps"]) > 1 else "",
                  c["steps"][2] if len(c["steps"]) > 2 else "",
                  c["transition"], c["notes"]] for c in cards]

    point_rows = [[p["material"], p["mode"], p["temp"], p["hrc"], p["hrc_min"],
                   p["hrc_max"], p["hold"], p["section"], p["quench"],
                   p["source"], p["status"], p["notes"]] for p in points]

    zone_rows = [[z["material"], z["t_from"], z["t_to"], z["kind"], z["action"],
                  z["trust"], z["source"], z["notes"]] for z in zones]

    mat_rows = [[k, v["gost"], v["group"], ""] for k, v in sorted(materials.items())]
    mode_rows = [[m, modes[m], ""] for m in mode_list]
    cool_rows = [[c, ""] for c in coolings]

    tables = [
        ("materials", ["Материал", "ГОСТ", "Группа", "Примечание"], mat_rows,
         [14, 20, 38, 30]),
        ("modes", ["Режим", "Доп. вкладка", "Примечание"], mode_rows, [26, 14, 30]),
        ("cooling", ["Среда", "Примечание"], cool_rows, [18, 30]),
        ("templates", ["Шаблон", "Материал", "Режим", "Среда", "HRC мин", "HRC макс",
                       "Признак твёрдости", "Примечание"], tpl_rows,
         [30, 12, 24, 16, 9, 9, 18, 60]),
        ("template_steps", ["Шаблон", "№ шага", "Температура, °C", "Мин. выход, мин",
                            "Коэф выхода, мин/мм", "Мин. выдержка, мин",
                            "Коэф выдержки, мин/мм"], step_rows,
         [30, 8, 15, 15, 20, 19, 21]),
        ("cards", ["Название карты", "Материал", "HRC мин", "HRC макс", "Признак цели",
                   "Шаг 1", "Шаг 2", "Шаг 3", "Переход", "Примечание"], card_rows,
         [38, 12, 9, 9, 13, 26, 26, 26, 34, 30]),
        ("points", ["Материал", "Режим", "Температура, °C", "HRC", "HRC мин", "HRC макс",
                    "Выдержка, ч", "Сечение, мм", "Среда закалки", "Источник",
                    "Статус", "Примечание"], point_rows,
         [12, 20, 15, 8, 9, 9, 12, 12, 26, 28, 9, 50]),
        ("zones", ["Материал", "Температура от", "Температура до", "Тип",
                   "Текст оператору", "Достоверность", "Источник", "Примечание"],
         zone_rows, [12, 14, 14, 30, 44, 30, 30, 50]),
    ]

    for name, header, rows, widths in tables:
        write_csv(name + ".csv", header, rows)

    write_xlsx(tables, report)

    print(f"Шаблонов: {len(templates)}, шагов: {len(step_rows)}")
    print(f"Карт: {len(cards)}")
    print(f"Точек: {len(points)}")
    print(f"Запретов: {len(zones)}")
    print(f"Материалов: {len(materials)}, режимов: {len(modes)}, сред: {len(coolings)}")
    print(f"Изменений: {len(report)}")
    bad = [r for r in report if r[2] == "ошибка"]
    print(f"Ошибок: {len(bad)}")
    for b in bad:
        print("   !!", b)


def write_csv(name, header, data):
    path = os.path.join(OUT, name)
    with open(path, "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f, delimiter=";")
        w.writerow(header)
        w.writerows(data)
    print(f"  -> {name} ({len(data)} строк)")


def write_xlsx(tables, report):
    wb = openpyxl.Workbook()
    wb.remove(wb.active)
    bold = Font(bold=True)

    for name, header, rows, widths in tables:
        ws = wb.create_sheet(name)
        ws.append(header)
        for c in ws[1]:
            c.font = bold
        for r in rows:
            ws.append(r)
        ws.freeze_panes = "A2"
        for i, w in enumerate(widths, start=1):
            ws.column_dimensions[get_column_letter(i)].width = w

    ws = wb.create_sheet("Отчёт изменений")
    ws.append(["Что", "Объект", "Поле", "Было", "Стало", "Причина"])
    for c in ws[1]:
        c.font = bold
    for r in report:
        ws.append(r)
    ws.freeze_panes = "A2"
    for i, w in enumerate([12, 40, 22, 40, 42, 50], start=1):
        ws.column_dimensions[get_column_letter(i)].width = w

    path = os.path.join(OUT, "Справочники_v2.xlsx")
    wb.save(path)
    print(f"  -> {os.path.basename(path)}")


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
