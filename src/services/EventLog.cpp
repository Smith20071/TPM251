#include "services/EventLog.h"
#include "data/Database.h"
#include <sqlite3.h>

Database*   EventLog::db_        = nullptr;
int         EventLog::user_id_   = 0;
std::string EventLog::user_name_;
std::string EventLog::last_error_;

void EventLog::init(Database* db) {
    db_ = db;
    user_id_ = 0;
    user_name_.clear();
    last_error_.clear();
}

void EventLog::setUser(const User& u) {
    user_id_   = u.id;
    user_name_ = u.name;
}

void EventLog::write(EventType type, const wxString& details, int device_id) {
    writeImpl(type, details, device_id, user_id_);
}

void EventLog::writeWithoutOperator(EventType type, const wxString& details,
                                    int device_id) {
    writeImpl(type, details, device_id, 0);
}

void EventLog::writeImpl(EventType type, const wxString& details,
                         int device_id, int operator_id) {
    if (!db_) {
        last_error_ = "EventLog: database not initialized";
        return;
    }

    std::string det = details.utf8_string();

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO log (created_at, event_id, details, operator, device_id) "
        "VALUES (datetime('now','localtime'), ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_->handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_->handle());
        return;
    }

    sqlite3_bind_int (stmt, 1, static_cast<int>(type));
    sqlite3_bind_text(stmt, 2, det.c_str(), -1, SQLITE_TRANSIENT);

    if (operator_id > 0)
        sqlite3_bind_int(stmt, 3, operator_id);
    else
        sqlite3_bind_null(stmt, 3);

    if (device_id > 0)
        sqlite3_bind_int(stmt, 4, device_id);
    else
        sqlite3_bind_null(stmt, 4);

    if (sqlite3_step(stmt) != SQLITE_DONE)
        last_error_ = sqlite3_errmsg(db_->handle());

    sqlite3_finalize(stmt);
}

bool EventLog::list(int limit, std::vector<LogEntry>& out) {
    out.clear();
    if (!db_) { last_error_ = "EventLog: database not initialized"; return false; }

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT l.id, l.created_at, l.event_id, et.name, l.details, "
        "       l.operator, u.name, l.device_id, d.name "
        "FROM log l "
        "JOIN event_types et ON l.event_id = et.id "
        "LEFT JOIN users   u ON l.operator  = u.id "
        "LEFT JOIN devices d ON l.device_id = d.id "
        "ORDER BY l.id DESC "
        "LIMIT ?";
    if (sqlite3_prepare_v2(db_->handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_->handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, limit);

    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        LogEntry e;
        e.id = sqlite3_column_int(stmt, 0);

        const unsigned char* t = sqlite3_column_text(stmt, 1);
        e.created_at = t ? reinterpret_cast<const char*>(t) : "";

        e.event_id = sqlite3_column_int(stmt, 2);
        const unsigned char* ev = sqlite3_column_text(stmt, 3);
        e.event_name = ev ? reinterpret_cast<const char*>(ev) : "";

        const unsigned char* d = sqlite3_column_text(stmt, 4);
        e.details = d ? reinterpret_cast<const char*>(d) : "";

        e.operator_id = sqlite3_column_int(stmt, 5);
        const unsigned char* n = sqlite3_column_text(stmt, 6);
        e.operator_name = n ? reinterpret_cast<const char*>(n) : "";

        if (sqlite3_column_type(stmt, 7) == SQLITE_NULL)
            e.device_id = 0;
        else
            e.device_id = sqlite3_column_int(stmt, 7);

        const unsigned char* dn = sqlite3_column_text(stmt, 8);
        e.device_name = dn ? reinterpret_cast<const char*>(dn) : "";

        out.push_back(std::move(e));
    }
    // Ошибку чтения (например, повреждённая база) надо показать, а не
    // молча отдать пустой список: иначе журнал выглядит «пустым»
    const bool ok = (rc == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_->handle());

    sqlite3_finalize(stmt);
    return ok;
}

bool EventLog::listAll(std::vector<LogEntry>& out) {
    // SQLite LIMIT принимает максимальное значение int — это все записи.
    return list(2147483647, out);
}

// ============================================================
//  Хелперы для сборки строки изменений
// ============================================================
namespace {

void appendChange(const wxString& field, const wxString& oldV,
                  const wxString& newV, wxString& changes) {
    if (oldV == newV) return;
    if (!changes.IsEmpty()) changes += "; ";
    changes += field + ": '" + oldV + "' -> '" + newV + "'";
}

wxString fmtDouble(double v) {
    if (v <= 0.0) return wxString("не указана");
    return wxString::Format("%.1f", v);
}

} // namespace

void EventLog::diff(const wxString& field, const std::string& oldV,
                    const std::string& newV, wxString& changes) {
    appendChange(field, wxString::FromUTF8(oldV.c_str()),
                        wxString::FromUTF8(newV.c_str()), changes);
}

void EventLog::diff(const wxString& field, int oldV, int newV, wxString& changes) {
    appendChange(field, wxString::Format("%d", oldV),
                        wxString::Format("%d", newV), changes);
}

void EventLog::diff(const wxString& field, double oldV, double newV, wxString& changes) {
    if (oldV == newV) return;
    if (!changes.IsEmpty()) changes += "; ";
    changes += field + ": " + fmtDouble(oldV) + " -> " + fmtDouble(newV);
}

void EventLog::diff(const wxString& field, bool oldV, bool newV, wxString& changes) {
    appendChange(field, oldV ? "да" : "нет", newV ? "да" : "нет", changes);
}

wxString EventLog::stepsToString(const std::vector<Step>& steps) {
    if (steps.empty()) return wxString("(нет)");
    wxString s;
    for (size_t i = 0; i < steps.size(); ++i) {
        if (i > 0) s += ", ";
        s += wxString::Format("%d/%d/%d",
            steps[i].temp, steps[i].rate_min, steps[i].hold_min);
    }
    return s;
}

void EventLog::diffSteps(const std::vector<Step>& oldSteps,
                         const std::vector<Step>& newSteps,
                         wxString& changes) {
    bool same = oldSteps.size() == newSteps.size();
    if (same) {
        for (size_t i = 0; i < oldSteps.size(); ++i) {
            if (oldSteps[i].temp     != newSteps[i].temp ||
                oldSteps[i].rate_min != newSteps[i].rate_min ||
                oldSteps[i].hold_min != newSteps[i].hold_min) {
                same = false;
                break;
            }
        }
    }
    if (same) return;
    if (!changes.IsEmpty()) changes += "; ";
    changes += "Шаги: [" + stepsToString(oldSteps) + "] -> [" + stepsToString(newSteps) + "]";
}
