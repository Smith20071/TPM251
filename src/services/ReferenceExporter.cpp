#include "services/ReferenceExporter.h"
#include "utils/Logger.h"

#include <sqlite3.h>
#include <wx/string.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace {

// Литералы в exe — CP1251, в CSV пишем UTF-8 (с BOM — Excel откроет сразу)
std::string U(const char* cp1251) {
    return wxString(cp1251).utf8_string();
}

std::string csvCell(const std::string& v) {
    bool quote = false;
    for (char c : v)
        if (c == ';' || c == '"' || c == '\n' || c == '\r') { quote = true; break; }
    if (!quote && !v.empty() && (v.front() == ' ' || v.back() == ' '))
        quote = true;
    if (!quote) return v;

    std::string out = "\"";
    for (char c : v) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += '"';
    return out;
}

std::string csvRow(const std::vector<std::string>& cells) {
    std::string line;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (i) line += ';';
        line += csvCell(cells[i]);
    }
    line += "\r\n";
    return line;
}

std::string colText(sqlite3_stmt* st, int idx) {
    const unsigned char* t = sqlite3_column_text(st, idx);
    return t ? reinterpret_cast<const char*>(t) : std::string();
}

std::string num(int v) {
    return std::to_string(v);
}

std::string num2(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s.empty() || s == "-0") s = "0";
    return s;
}

struct FileOut {
    std::string name;
    std::string csv;
};

bool query(sqlite3* db, const char* sql, const std::function<bool(sqlite3_stmt*)>& row,
           std::string& err) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) {
        err = sqlite3_errmsg(db);
        return false;
    }
    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        if (!row(st)) {
            err = "ошибка чтения строки";
            sqlite3_finalize(st);
            return false;
        }
    }
    if (rc != SQLITE_DONE) {
        err = sqlite3_errmsg(db);
        sqlite3_finalize(st);
        return false;
    }
    sqlite3_finalize(st);
    return true;
}

} // namespace

const std::vector<std::string>& ReferenceExporter::fileNames() {
    static const std::vector<std::string> names = {
        "materials.csv", "modes.csv", "cooling.csv", "templates.csv",
        "template_steps.csv", "cards.csv", "points.csv", "zones.csv"
    };
    return names;
}

int RefExportReport::totalRows() const {
    return materials.rows + modes.rows + cooling.rows + templates.rows +
           steps.rows + cards.rows + points.rows + zones.rows;
}

ReferenceExporter::ReferenceExporter(Database& db) : db_(db) {}

bool ReferenceExporter::run(const std::string& zipPath, RefExportReport& out) {
    out = RefExportReport();
    lastError_.clear();

    sqlite3* db = db_.handle();
    if (!db) {
        lastError_ = U("база не открыта");
        return false;
    }

    const std::string bom = "\xEF\xBB\xBF";
    std::vector<FileOut> files;
    std::string err;

    // --- materials.csv: только видимые ---
    {
        FileOut f{ "materials.csv", bom + csvRow({ U("Материал"), U("ГОСТ"),
                                                   U("Группа"), U("Примечание") }) };
        if (!query(db, "SELECT name, gost, group_name, notes FROM materials "
                       "WHERE hidden=0 ORDER BY sort_order, name",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), colText(st,1), colText(st,2), colText(st,3) });
                       out.materials.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("materials.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- modes.csv ---
    {
        FileOut f{ "modes.csv", bom + csvRow({ U("Режим"), U("Доп. вкладка"), U("Примечание") }) };
        if (!query(db, "SELECT name, extra_tab, notes FROM modes "
                       "WHERE hidden=0 ORDER BY sort_order, name",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), num(sqlite3_column_int(st,1)), colText(st,2) });
                       out.modes.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("modes.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- cooling.csv ---
    {
        FileOut f{ "cooling.csv", bom + csvRow({ U("Среда"), U("Примечание") }) };
        if (!query(db, "SELECT name, notes FROM cooling "
                       "WHERE hidden=0 ORDER BY sort_order, name",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), colText(st,1) });
                       out.cooling.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("cooling.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- templates.csv ---
    {
        FileOut f{ "templates.csv", bom + csvRow({ U("Шаблон"), U("Материал"), U("Режим"),
                                                   U("Среда"), U("HRC мин"), U("HRC макс"),
                                                   U("Признак твёрдости"), U("Примечание") }) };
        if (!query(db,
                   "SELECT d.name, m.name, mo.name, c.name, d.hard_min, d.hard_max, "
                   "       d.hard_sign, d.notes "
                   "FROM defaults d "
                   "JOIN materials m ON m.id = d.material_id "
                   "JOIN modes mo ON mo.id = d.mode_id "
                   "JOIN cooling c ON c.id = d.cooling_id "
                   "WHERE d.hidden=0 ORDER BY m.name, d.name",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), colText(st,1), colText(st,2),
                                         colText(st,3), num(sqlite3_column_int(st,4)),
                                         num(sqlite3_column_int(st,5)),
                                         colText(st,6), colText(st,7) });
                       out.templates.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("templates.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- template_steps.csv: шаги только видимых шаблонов ---
    {
        FileOut f{ "template_steps.csv", bom + csvRow({ U("Шаблон"), U("№ шага"),
                                                        U("Температура, °C"), U("Мин. выход, мин"),
                                                        U("Коэф выхода, мин/мм"),
                                                        U("Мин. выдержка, мин"),
                                                        U("Коэф выдержки, мин/мм") }) };
        if (!query(db,
                   "SELECT d.name, s.number, s.temp, s.min_rate, s.coeff_rate, "
                   "       s.min_hold, s.coeff_hold "
                   "FROM default_steps s JOIN defaults d ON d.id = s.default_id "
                   "WHERE d.hidden=0 ORDER BY d.name, s.number",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), num(sqlite3_column_int(st,1)),
                                         num(sqlite3_column_int(st,2)),
                                         num(sqlite3_column_int(st,3)),
                                         num2(sqlite3_column_double(st,4)),
                                         num(sqlite3_column_int(st,5)),
                                         num2(sqlite3_column_double(st,6)) });
                       out.steps.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("template_steps.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- cards.csv: справочные карты ---
    // Заголовки совпадают с полями формы шаблона: «Примечание» -> notes,
    // «Назначение» -> purpose. Старые «Признак цели» и «Переход» импорт
    // по-прежнему понимает.
    {
        FileOut f{ "cards.csv", bom + csvRow({ U("Название карты"), U("Материал"),
                                               U("HRC мин"), U("HRC макс"),
                                               U("Примечание"), U("Шаг 1"), U("Шаг 2"),
                                               U("Шаг 3"), U("Назначение") }) };
        if (!query(db,
                   "SELECT r.name, m.name, r.hard_min, r.hard_max, r.notes, "
                   "       o1.name, o2.name, o3.name, r.purpose "
                   "FROM default_routes r "
                   "JOIN materials m ON m.id = r.material_id "
                   "LEFT JOIN defaults o1 ON o1.id = r.op1_id "
                   "LEFT JOIN defaults o2 ON o2.id = r.op2_id "
                   "LEFT JOIN defaults o3 ON o3.id = r.op3_id "
                   "WHERE r.hidden=0 ORDER BY m.name, r.name",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), colText(st,1),
                                         num(sqlite3_column_int(st,2)),
                                         num(sqlite3_column_int(st,3)),
                                         colText(st,4), colText(st,5), colText(st,6),
                                         colText(st,7), colText(st,8) });
                       out.cards.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("cards.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- points.csv: точки отпуска, кроме скрытых (status = hidden) ---
    {
        FileOut f{ "points.csv", bom + csvRow({ U("Материал"), U("Режим"),
                                                U("Температура, °C"), U("HRC"),
                                                U("HRC мин"), U("HRC макс"),
                                                U("Выдержка, ч"), U("Сечение, мм"),
                                                U("Среда закалки"), U("Источник"),
                                                U("Статус"), U("Примечание") }) };
        if (!query(db,
                   "SELECT m.name, mo.name, c.temp, c.hardness, c.hard_min, c.hard_max, "
                   "       c.hold_h, c.section_mm, c.quench, c.src_name, c.status, c.notes "
                   "FROM curves c "
                   "JOIN materials m ON m.id = c.material_id "
                   "JOIN modes mo ON mo.id = c.mode_id "
                   "WHERE COALESCE(c.status, 'active') <> 'hidden' "
                   "ORDER BY m.name, mo.name, c.temp",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), colText(st,1),
                                         num(sqlite3_column_int(st,2)),
                                         num2(sqlite3_column_double(st,3)),
                                         num(sqlite3_column_int(st,4)),
                                         num(sqlite3_column_int(st,5)),
                                         num2(sqlite3_column_double(st,6)),
                                         num(sqlite3_column_int(st,7)),
                                         colText(st,8), colText(st,9),
                                         colText(st,10), colText(st,11) });
                       out.points.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("points.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- zones.csv: предупреждения ---
    {
        FileOut f{ "zones.csv", bom + csvRow({ U("Материал"), U("Режим"),
                                               U("Температура от"), U("Температура до"),
                                               U("Тип"), U("Текст оператору"),
                                               U("Достоверность"), U("Источник"),
                                               U("Примечание") }) };
        if (!query(db,
                   "SELECT m.name, mo.name, e.temp_from, e.temp_to, e.kind, e.warning, "
                   "       e.trust, e.source "
                   "FROM exclusions e "
                   "JOIN materials m ON m.id = e.material_id "
                   "LEFT JOIN modes mo ON mo.id = e.mode_id "
                   "ORDER BY m.name, e.temp_from",
                   [&](sqlite3_stmt* st) {
                       f.csv += csvRow({ colText(st,0), colText(st,1),
                                         num(sqlite3_column_int(st,2)),
                                         num(sqlite3_column_int(st,3)),
                                         colText(st,4), colText(st,5),
                                         colText(st,6), colText(st,7) });
                       out.zones.rows++;
                       return true;
                   }, err)) {
            lastError_ = U("zones.csv: ") + err;
            return false;
        }
        files.push_back(std::move(f));
    }

    // --- пишем архив ---
    const wxString zipName = wxString::FromUTF8(zipPath.c_str());
    wxFFileOutputStream file(zipName);
    if (!file.IsOk()) {
        lastError_ = U("не удалось создать файл архива");
        return false;
    }

    wxZipOutputStream zip(file);
    for (const auto& f : files) {
        if (!zip.PutNextEntry(wxString::FromUTF8(f.name.c_str()))) {
            lastError_ = U("не удалось добавить в архив файл ") + f.name;
            return false;
        }
        if (!f.csv.empty() &&
            zip.Write(f.csv.data(), f.csv.size()).LastWrite() != f.csv.size()) {
            lastError_ = U("ошибка записи в архив файла ") + f.name;
            return false;
        }
    }
    if (!zip.Close()) {
        lastError_ = U("ошибка записи архива");
        return false;
    }
    if (!file.Close()) {
        lastError_ = U("ошибка закрытия файла архива");
        return false;
    }

    out.ok = true;
    Logger::info(wxString::Format(
        "Экспорт справочников: %s (материалов %d, режимов %d, сред %d, "
        "шаблонов %d, шагов %d, карт %d, точек %d, предупреждений %d)",
        zipName, out.materials.rows, out.modes.rows, out.cooling.rows,
        out.templates.rows, out.steps.rows, out.cards.rows,
        out.points.rows, out.zones.rows).ToStdString());
    return true;
}
