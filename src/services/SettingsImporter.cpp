#include "services/SettingsImporter.h"
#include "services/ArchiveUtil.h"
#include "services/CsvUtil.h"

#include <map>
#include <set>
#include <sqlite3.h>

#include <wx/filename.h>

#include "utils/Logger.h"

namespace {

struct Stmt {
    sqlite3_stmt* st = nullptr;
    bool ok = false;

    Stmt(sqlite3* db, const char* sql) {
        ok = sqlite3_prepare_v2(db, sql, -1, &st, nullptr) == SQLITE_OK;
    }
    ~Stmt() { if (st) sqlite3_finalize(st); }

    void text(int i, const std::string& v) {
        sqlite3_bind_text(st, i, v.c_str(), -1, SQLITE_TRANSIENT);
    }
    void i32(int i, int v)  { sqlite3_bind_int(st, i, v); }
    void null(int i)        { sqlite3_bind_null(st, i); }
    bool done()             { return ok && sqlite3_step(st) == SQLITE_DONE; }
};

std::string fText(const std::map<std::string, std::string>& f,
                  const std::string& key, const std::string& def = "") {
    auto it = f.find(key);
    return it == f.end() ? def : it->second;
}

int fInt(const std::map<std::string, std::string>& f,
         const std::string& key, int def) {
    auto it = f.find(key);
    if (it == f.end()) return def;
    return csvutil::toInt(it->second);
}

// Сравнение раздела: заголовок в файле — UTF-8, литерал в exe — CP1251
bool isSection(const std::string& section, const char* cp1251Name) {
    return wxString::FromUTF8(csvutil::normHeader(section).c_str()) ==
           wxString(cp1251Name);
}

} // namespace

SettingsImporter::SettingsImporter(Database& db) : db_(db) {}

void SettingsImporter::addProblem(SettingsImportReport& out, const wxString& text) {
    if (out.problems.size() < 300) out.problems.push_back(text);
    out.errors++;
}

bool SettingsImporter::loadAll(const std::string& path, SettingsImportReport& out) {
    rows_.clear();

    std::string dir = path + "\\";
    archiveutil::TempDir tempArchive;
    {
        const wxString in = wxString::FromUTF8(path.c_str());
        if (!wxFileName::DirExists(in)) {
            if (!wxFileName::FileExists(in)) {
                lastError_ = wxString("Не найдена папка или архив: " + in).utf8_string();
                addProblem(out, wxString::FromUTF8(lastError_));
                return false;
            }
            std::string err;
            if (!tempArchive.unpack(path, err)) {
                lastError_ = wxString("Архив не распакован: " + wxString::FromUTF8(err))
                                 .utf8_string();
                addProblem(out, wxString::FromUTF8(lastError_));
                return false;
            }
            dir = tempArchive.path().utf8_string() + "\\";
        }
    }

    std::vector<std::string> header;
    std::vector<std::vector<std::string>> table;
    std::string err;

    if (!csvutil::loadTable(dir + "settings.csv", header, table, err)) {
        lastError_ = wxString("settings.csv: " + wxString::FromUTF8(err)).utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    const int cSection = csvutil::findCol(header, {"раздел", "категория"});
    const int cName    = csvutil::findCol(header, {"имя", "name"});
    const int cParam   = csvutil::findCol(header, {"параметр", "поле", "ключ"});
    const int cValue   = csvutil::findCol(header, {"значение", "value"});

    if (cSection < 0 || cParam < 0 || cValue < 0) {
        lastError_ = wxString("settings.csv: нужны колонки «Раздел», «Параметр», «Значение»")
                         .utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    int line = 1;
    for (const auto& r : table) {
        ++line;
        Row row;
        row.line = line;
        row.section = (cSection < static_cast<int>(r.size())) ? r[cSection] : "";
        row.name    = (cName >= 0 && cName < static_cast<int>(r.size())) ? r[cName] : "";
        row.param   = (cParam < static_cast<int>(r.size())) ? r[cParam] : "";
        row.value   = (cValue < static_cast<int>(r.size())) ? r[cValue] : "";
        rows_.push_back(row);
    }
    return true;
}

bool SettingsImporter::validate(const std::string& path, SettingsImportReport& out) {
    out = SettingsImportReport();
    if (!loadAll(path, out)) return false;
    return process(false, out);
}

bool SettingsImporter::run(const std::string& path, SettingsImportReport& out) {
    out = SettingsImportReport();
    if (!loadAll(path, out)) return false;
    return process(true, out);
}

bool SettingsImporter::process(bool write, SettingsImportReport& out) {
    sqlite3* db = db_.handle();
    if (!db) {
        lastError_ = wxString("база не открыта").utf8_string();
        return false;
    }

    if (write && !db_.exec("BEGIN")) {
        lastError_ = db_.lastError();
        return false;
    }

    // ---------- Общие параметры ----------
    struct GeneralField { const char* name; bool isInt; int lo, hi; };
    static const GeneralField generalFields[] = {
        { "poll_interval_sec", true, 1, 3600 },
        { "read_attempts", true, 1, 5 },
        { "confirm_start", true, 0, 1 },
        { "last_layout", true, 1, 8 },
        { "telemetry_scale", true, 1, 1440 },
        { "history_depth_days", true, 1, 3650 },
        { "sound_enabled", true, 0, 1 },
        { "sound_duration_sec", true, 0, 3600 },
        { "sound_volume", true, 0, 100 },
        { "close_action", false, 0, 0 },
    };

    for (const auto& row : rows_) {
        if (!isSection(row.section, "общие")) continue;
        out.general.rows++;

        const GeneralField* field = nullptr;
        for (const auto& f : generalFields)
            if (row.param == f.name) { field = &f; break; }

        if (!field) {
            addProblem(out, wxString::Format(
                "Неизвестный общий параметр «%s» (строка %d) — пропущен",
                wxString::FromUTF8(row.param), row.line));
            out.general.skipped++;
            continue;
        }

        if (field->isInt) {
            const int v = csvutil::toInt(row.value);
            if (v < field->lo || v > field->hi) {
                addProblem(out, wxString::Format(
                    "Параметр «%s» = «%s» вне допустимого диапазона %d..%d (строка %d) — пропущен",
                    wxString::FromUTF8(row.param), wxString::FromUTF8(row.value),
                    field->lo, field->hi, row.line));
                out.general.skipped++;
                continue;
            }
            if (write) {
                const std::string sql = std::string("UPDATE app_settings SET ") +
                                        field->name + "=? WHERE id=1";
                Stmt s(db, sql.c_str());
                s.i32(1, v);
                if (!s.done()) {
                    db_.exec("ROLLBACK");
                    lastError_ = sqlite3_errmsg(db);
                    return false;
                }
            }
        } else {
            if (row.value != "tray" && row.value != "close") {
                addProblem(out, wxString::Format(
                    "Параметр «%s» = «%s» недопустим (ожидается tray или close), строка %d",
                    wxString::FromUTF8(row.param), wxString::FromUTF8(row.value), row.line));
                out.general.skipped++;
                continue;
            }
            if (write) {
                Stmt s(db, "UPDATE app_settings SET close_action=? WHERE id=1");
                s.text(1, row.value);
                if (!s.done()) {
                    db_.exec("ROLLBACK");
                    lastError_ = sqlite3_errmsg(db);
                    return false;
                }
            }
        }
        if (write) out.general.updated++;
    }

    // ---------- Интерфейсы связи ----------
    std::map<std::string, std::map<std::string, std::string>> conns;
    for (const auto& row : rows_) {
        if (!isSection(row.section, "интерфейс")) continue;
        out.connections.rows++;
        if (row.name.empty()) {
            addProblem(out, wxString::Format(
                "Интерфейс без имени (строка %d) — пропущен", row.line));
            out.connections.skipped++;
            continue;
        }
        conns[row.name][row.param] = row.value;
    }

    std::set<std::string> allConnNames;
    for (const auto& kv : conns) allConnNames.insert(kv.first);

    for (const auto& kv : conns) {
        const std::string& name = kv.first;
        const auto& f = kv.second;

        int existingCount = 0;
        int existingId = 0;
        {
            Stmt q(db, "SELECT id FROM connections WHERE name=?");
            q.text(1, name);
            if (q.ok) {
                while (sqlite3_step(q.st) == SQLITE_ROW) {
                    existingId = sqlite3_column_int(q.st, 0);
                    ++existingCount;
                }
            }
        }
        if (existingCount > 1) {
            out.connections.skipped++;
            addProblem(out, wxString::Format(
                "Интерфейс «%s» пропущен: в базе несколько интерфейсов с таким именем",
                wxString::FromUTF8(name)));
            continue;
        }

        if (!write) {
            if (existingCount == 1) out.connections.updated++;
            else                    out.connections.created++;
            continue;
        }

        const int kind      = fInt(f, "kind", 0);
        const std::string host = fText(f, "host");
        const int port      = fInt(f, "port", 502);
        const std::string comPort = fText(f, "com_port", "COM1");
        const int baud      = fInt(f, "baud", 9600);
        const int dataBits  = fInt(f, "data_bits", 8);
        const int parity    = fInt(f, "parity", 0);
        const int stopBits  = fInt(f, "stop_bits", 1);
        const int timeout   = fInt(f, "timeout_ms", 1000);
        const int enable    = fInt(f, "enable", 1);
        const int sortOrder = fInt(f, "sort_order", 0);
        const std::string notes = fText(f, "notes");

        if (existingCount == 1) {
            Stmt s(db, "UPDATE connections SET kind=?, host=?, port=?, com_port=?, "
                       "baud=?, data_bits=?, parity=?, stop_bits=?, timeout_ms=?, "
                       "enable=?, sort_order=?, notes=? WHERE id=?");
            s.i32(1, kind); s.text(2, host); s.i32(3, port); s.text(4, comPort);
            s.i32(5, baud); s.i32(6, dataBits); s.i32(7, parity); s.i32(8, stopBits);
            s.i32(9, timeout); s.i32(10, enable); s.i32(11, sortOrder);
            s.text(12, notes); s.i32(13, existingId);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.connections.updated++;
        } else {
            Stmt s(db, "INSERT INTO connections (name, kind, host, port, com_port, "
                       "baud, data_bits, parity, stop_bits, timeout_ms, enable, "
                       "sort_order, notes) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)");
            s.text(1, name); s.i32(2, kind); s.text(3, host); s.i32(4, port);
            s.text(5, comPort); s.i32(6, baud); s.i32(7, dataBits); s.i32(8, parity);
            s.i32(9, stopBits); s.i32(10, timeout); s.i32(11, enable);
            s.i32(12, sortOrder); s.text(13, notes);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.connections.created++;
        }
    }

    // Все имена интерфейсов в базе (после импорта) — для ссылок печей
    {
        Stmt q(db, "SELECT name FROM connections");
        if (q.ok)
            while (sqlite3_step(q.st) == SQLITE_ROW) {
                const unsigned char* n = sqlite3_column_text(q.st, 0);
                if (n) allConnNames.insert(reinterpret_cast<const char*>(n));
            }
    }

    // ---------- Печи ----------
    std::map<std::string, std::map<std::string, std::string>> devices;
    for (const auto& row : rows_) {
        if (!isSection(row.section, "печь")) continue;
        out.devices.rows++;
        devices[row.name][row.param] = row.value;
    }

    for (const auto& kv : devices) {
        const std::string& key = kv.first;
        const auto& f = kv.second;
        const int id = csvutil::toInt(key);
        if (id < 1 || id > 8) {
            out.devices.skipped++;
            addProblem(out, wxString::Format(
                "Печь с номером «%s» пропущена: номер должен быть 1..8",
                wxString::FromUTF8(key)));
            continue;
        }

        const std::string connName = fText(f, "connection");
        if (!connName.empty() && !allConnNames.count(connName)) {
            out.devices.skipped++;
            addProblem(out, wxString::Format(
                "Печь %d пропущена: интерфейс «%s» не найден",
                id, wxString::FromUTF8(connName)));
            continue;
        }

        int connId = 0;
        if (!connName.empty()) {
            Stmt q(db, "SELECT id FROM connections WHERE name=?");
            q.text(1, connName);
            if (q.ok && sqlite3_step(q.st) == SQLITE_ROW)
                connId = sqlite3_column_int(q.st, 0);
        }

        int exists = 0;
        {
            Stmt q(db, "SELECT count(*) FROM devices WHERE id=?");
            q.i32(1, id);
            if (q.ok && sqlite3_step(q.st) == SQLITE_ROW)
                exists = sqlite3_column_int(q.st, 0);
        }

        if (!write) {
            if (exists) out.devices.updated++;
            else        out.devices.created++;
            continue;
        }

        const std::string name = fText(f, "name");
        const int addr        = fInt(f, "addr", 16);
        const int enable      = fInt(f, "enable", 0);
        const int service     = fInt(f, "service", 1);
        const int recovery    = fInt(f, "recovery_sec", 30);
        const int sortOrder   = fInt(f, "sort_order", 0);
        const std::string notes = fText(f, "notes");
        const int warmupTemp  = fInt(f, "warmup_temp", 400);
        const int warmupRamp  = fInt(f, "warmup_ramp_min", 60);
        const int warmupHold  = fInt(f, "warmup_hold_min", 120);
        const int warmupExtra = fInt(f, "warmup_extra_min", 20);
        const int warmupSlot  = fInt(f, "warmup_slot", 3);
        const int warmupReady = fInt(f, "warmup_ready_min", 510);

        if (exists) {
            Stmt s(db, "UPDATE devices SET name=?, addr=?, connection_id=?, enable=?, "
                       "service=?, recovery_sec=?, sort_order=?, notes=?, "
                       "warmup_temp=?, warmup_ramp_min=?, warmup_hold_min=?, "
                       "warmup_extra_min=?, warmup_slot=?, warmup_ready_min=?, "
                       "updated_at=datetime('now','localtime') WHERE id=?");
            s.text(1, name); s.i32(2, addr);
            if (connId > 0) s.i32(3, connId); else s.null(3);
            s.i32(4, enable); s.i32(5, service); s.i32(6, recovery);
            s.i32(7, sortOrder); s.text(8, notes);
            s.i32(9, warmupTemp); s.i32(10, warmupRamp); s.i32(11, warmupHold);
            s.i32(12, warmupExtra); s.i32(13, warmupSlot); s.i32(14, warmupReady);
            s.i32(15, id);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.devices.updated++;
        } else {
            Stmt s(db, "INSERT INTO devices (id, name, addr, connection_id, enable, "
                       "service, recovery_sec, sort_order, notes, warmup_temp, "
                       "warmup_ramp_min, warmup_hold_min, warmup_extra_min, "
                       "warmup_slot, warmup_ready_min) "
                       "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
            s.i32(1, id); s.text(2, name); s.i32(3, addr);
            if (connId > 0) s.i32(4, connId); else s.null(4);
            s.i32(5, enable); s.i32(6, service); s.i32(7, recovery);
            s.i32(8, sortOrder); s.text(9, notes);
            s.i32(10, warmupTemp); s.i32(11, warmupRamp); s.i32(12, warmupHold);
            s.i32(13, warmupExtra); s.i32(14, warmupSlot); s.i32(15, warmupReady);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.devices.created++;
        }
    }

    if (write) {
        Stmt fk(db, "PRAGMA foreign_key_check");
        if (fk.ok && sqlite3_step(fk.st) == SQLITE_ROW) {
            db_.exec("ROLLBACK");
            lastError_ = wxString("нарушена целостность ссылок — импорт отменён").utf8_string();
            return false;
        }
        if (!db_.exec("COMMIT")) {
            db_.exec("ROLLBACK");
            lastError_ = db_.lastError();
            return false;
        }
    }

    out.ok = (out.errors == 0);
    return true;
}
