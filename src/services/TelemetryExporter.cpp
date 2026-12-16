#include "services/TelemetryExporter.h"
#include "utils/Logger.h"

#include <sqlite3.h>
#include <wx/ffile.h>
#include <wx/string.h>

#include <cstdio>
#include <string>

namespace {

std::string U(const char* cp1251) {
    return wxString(cp1251).utf8_string();
}

std::string csvCell(const std::string& v) {
    bool quote = false;
    for (char c : v)
        if (c == ';' || c == '"' || c == '\n' || c == '\r') { quote = true; break; }
    if (!quote) return v;

    std::string out = "\"";
    for (char c : v) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += '"';
    return out;
}

std::string num(double v, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, v);
    return std::string(buf);
}

} // namespace

TelemetryExporter::TelemetryExporter(Database& db) : db_(db) {}

bool TelemetryExporter::run(const std::string& csvPath,
                            int deviceId,
                            const std::string& fromIso,
                            const std::string& toIso,
                            TelemetryExportReport& out) {
    out = TelemetryExportReport();
    lastError_.clear();

    sqlite3* db = db_.handle();
    if (!db) {
        lastError_ = U("база не открыта");
        return false;
    }

    wxFFile file(wxString::FromUTF8(csvPath.c_str()), "wb");
    if (!file.IsOpened()) {
        lastError_ = U("не удалось создать файл");
        return false;
    }

    auto put = [&](const std::string& s) -> bool {
        return s.empty() || file.Write(s.data(), s.size()) == s.size();
    };

    // Заголовок: UTF-8 с BOM, ';' — как у справочников
    if (!put("\xEF\xBB\xBF" +
             U("Печь") + ";" + U("Имя печи") + ";" + U("Время") + ";" +
             U("Температура, °C") + ";" + U("Уставка, °C") + ";" +
             U("Мощность, %") + "\r\n")) {
        lastError_ = U("ошибка записи файла");
        return false;
    }

    std::string sql =
        "SELECT t.device_id, d.name, t.created_at, t.temp, t.setpoint, t.output "
        "FROM telemetry t JOIN devices d ON d.id = t.device_id WHERE 1=1 ";
    if (deviceId > 0)       sql += "AND t.device_id = ? ";
    if (!fromIso.empty())   sql += "AND t.created_at >= ? ";
    if (!toIso.empty())     sql += "AND t.created_at <= ? ";
    sql += "ORDER BY t.device_id, t.created_at";

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db);
        return false;
    }

    int param = 1;
    if (deviceId > 0)     sqlite3_bind_int(st, param++, deviceId);
    if (!fromIso.empty()) sqlite3_bind_text(st, param++, fromIso.c_str(), -1, SQLITE_TRANSIENT);
    if (!toIso.empty())   sqlite3_bind_text(st, param++, toIso.c_str(), -1, SQLITE_TRANSIENT);

    int lastDevice = -1;
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const int id = sqlite3_column_int(st, 0);
        const unsigned char* nm  = sqlite3_column_text(st, 1);
        const unsigned char* ts  = sqlite3_column_text(st, 2);

        const std::string name = nm ? reinterpret_cast<const char*>(nm) : "";
        const std::string time = ts ? reinterpret_cast<const char*>(ts) : "";

        const bool hasSet = sqlite3_column_type(st, 4) != SQLITE_NULL;
        const bool hasOut = sqlite3_column_type(st, 5) != SQLITE_NULL;

        std::string line;
        line += csvCell(std::to_string(id)); line += ';';
        line += csvCell(name);               line += ';';
        line += csvCell(time);               line += ';';
        line += num(sqlite3_column_double(st, 3), 2); line += ';';
        line += hasSet ? num(sqlite3_column_double(st, 4), 2) : std::string(); line += ';';
        line += hasOut ? num(sqlite3_column_int(st, 5) / 10.0, 1) : std::string();
        line += "\r\n";

        if (!put(line)) {
            lastError_ = U("ошибка записи файла");
            sqlite3_finalize(st);
            return false;
        }

        if (id != lastDevice) {
            lastDevice = id;
            out.devices++;
        }
        out.rows++;
    }

    if (rc != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
        return false;
    }
    sqlite3_finalize(st);

    if (!file.Close()) {
        lastError_ = U("ошибка закрытия файла");
        return false;
    }

    out.ok = true;
    Logger::info(wxString::Format(
        "Экспорт телеметрии: %s, печей %d, строк %d",
        wxString::FromUTF8(csvPath.c_str()), out.devices, out.rows).ToStdString());
    return true;
}
