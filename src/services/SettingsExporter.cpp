#include "services/SettingsExporter.h"
#include "services/CsvWrite.h"
#include "utils/Logger.h"

#include <sqlite3.h>
#include <wx/string.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <string>
#include <vector>

using namespace csvwrite;

namespace {

std::string colText(sqlite3_stmt* st, int idx) {
    const unsigned char* t = sqlite3_column_text(st, idx);
    return t ? reinterpret_cast<const char*>(t) : std::string();
}

} // namespace

SettingsExporter::SettingsExporter(Database& db) : db_(db) {}

bool SettingsExporter::run(const std::string& zipPath, SettingsExportReport& out) {
    out = SettingsExportReport();
    lastError_.clear();

    sqlite3* db = db_.handle();
    if (!db) {
        lastError_ = U("база не открыта");
        return false;
    }

    std::string csv = "\xEF\xBB\xBF" +
        row({ U("Раздел"), U("Имя"), U("Параметр"), U("Значение") });

    // --- Общие параметры ---
    {
        struct Field { const char* name; };
        static const Field fields[] = {
            { "poll_interval_sec" }, { "read_attempts" }, { "confirm_start" }, { "last_layout" },
            { "telemetry_scale" }, { "close_action" }, { "history_depth_days" },
            { "sound_enabled" }, { "sound_duration_sec" }, { "sound_volume" },
        };
        for (const auto& f : fields) {
            const std::string sql = std::string("SELECT ") + f.name +
                                    " FROM app_settings WHERE id=1";
            sqlite3_stmt* st = nullptr;
            if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK)
                continue;
            if (sqlite3_step(st) == SQLITE_ROW) {
                csv += row({ U("Общие"), std::string(), f.name, colText(st, 0) });
                out.general++;
            }
            sqlite3_finalize(st);
        }
    }

    // --- Интерфейсы связи ---
    {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db,
                "SELECT name, kind, host, port, com_port, baud, data_bits, parity, "
                "       stop_bits, timeout_ms, enable, sort_order, notes "
                "FROM connections ORDER BY sort_order, id",
                -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const std::string name = colText(st, 0);
                const struct { const char* key; int idx; } fields[] = {
                    { "kind", 1 }, { "host", 2 }, { "port", 3 }, { "com_port", 4 },
                    { "baud", 5 }, { "data_bits", 6 }, { "parity", 7 }, { "stop_bits", 8 },
                    { "timeout_ms", 9 }, { "enable", 10 }, { "sort_order", 11 },
                    { "notes", 12 },
                };
                for (const auto& f : fields)
                    csv += row({ U("Интерфейс"), name, f.key, colText(st, f.idx) });
                out.connections++;
            }
            sqlite3_finalize(st);
        }
    }

    // --- Печи ---
    {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db,
                "SELECT d.id, d.name, d.addr, COALESCE(c.name, ''), d.enable, "
                "       d.service, d.recovery_sec, d.sort_order, d.notes, "
                "       d.warmup_temp, d.warmup_ramp_min, d.warmup_hold_min, "
                "       d.warmup_extra_min, d.warmup_slot, d.warmup_ready_min "
                "FROM devices d LEFT JOIN connections c ON c.id = d.connection_id "
                "ORDER BY d.sort_order, d.id",
                -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                // Ключ печи — её номер (id 1..8): имя может совпадать
                const std::string devKey = std::to_string(sqlite3_column_int(st, 0));
                const struct { const char* key; int idx; } fields[] = {
                    { "name", 1 }, { "addr", 2 }, { "connection", 3 }, { "enable", 4 },
                    { "service", 5 }, { "recovery_sec", 6 }, { "sort_order", 7 },
                    { "notes", 8 }, { "warmup_temp", 9 },
                    { "warmup_ramp_min", 10 }, { "warmup_hold_min", 11 },
                    { "warmup_extra_min", 12 }, { "warmup_slot", 13 },
                    { "warmup_ready_min", 14 },
                };
                for (const auto& f : fields)
                    csv += row({ U("Печь"), devKey, f.key, colText(st, f.idx) });
                out.devices++;
            }
            sqlite3_finalize(st);
        }
    }

    // --- ZIP ---
    const wxString zipName = wxString::FromUTF8(zipPath.c_str());
    wxFFileOutputStream file(zipName);
    if (!file.IsOk()) {
        lastError_ = U("не удалось создать файл архива");
        return false;
    }

    wxZipOutputStream zip(file);
    if (!zip.PutNextEntry("settings.csv")) {
        lastError_ = U("не удалось добавить в архив settings.csv");
        return false;
    }
    if (!csv.empty() && zip.Write(csv.data(), csv.size()).LastWrite() != csv.size()) {
        lastError_ = U("ошибка записи settings.csv");
        return false;
    }
    if (!zip.Close() || !file.Close()) {
        lastError_ = U("ошибка записи архива");
        return false;
    }

    out.ok = true;
    Logger::info(wxString::Format(
        "Экспорт настроек: %s (общих %d, интерфейсов %d, печей %d)",
        zipName, out.general, out.connections, out.devices).ToStdString());
    return true;
}
