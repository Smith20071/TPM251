#include "services/TelemetryLog.h"
#include "services/PidTestRegistry.h"
#include <sqlite3.h>

Database* TelemetryLog::db_ = nullptr;
wxString  TelemetryLog::lastError_;

void TelemetryLog::init(Database* db) {
    db_ = db;
    lastError_.clear();
}

void TelemetryLog::write(const DeviceState& state) {
    if (!db_) {
        lastError_ = "TelemetryLog: database not initialized";
        return;
    }
    if (!state.connected) return;          // нет связи — не пишем
    if (state.lastUpdate.empty()) return;  // нет времени — не пишем

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO telemetry (device_id, created_at, temp, setpoint, output, target_setpoint, pid_test_no, mode, program, step) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_->handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        lastError_ = wxString::FromUTF8(sqlite3_errmsg(db_->handle()));
        return;
    }

    sqlite3_bind_int (stmt, 1, state.id);
    sqlite3_bind_text(stmt, 2, state.lastUpdate.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, state.temperature);
    if (state.has_setpoint)
        sqlite3_bind_double(stmt, 4, state.setpoint);
    else
        sqlite3_bind_null(stmt, 4);
    sqlite3_bind_int (stmt, 5, state.output);
    if (state.has_target_setpoint)
        sqlite3_bind_double(stmt, 6, state.target_setpoint);
    else
        sqlite3_bind_null(stmt, 6);
    sqlite3_bind_int(stmt, 7, PidTestRegistry::activeTestNo(state.id));
    sqlite3_bind_int(stmt, 8, state.mode);
    sqlite3_bind_int(stmt, 9, state.program);
    sqlite3_bind_int(stmt, 10, state.step);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        lastError_ = wxString::FromUTF8(sqlite3_errmsg(db_->handle()));
    }
    sqlite3_finalize(stmt);
}

bool TelemetryLog::purgeOlderThan(const wxString& isoDateTime) {
    if (!db_) {
        lastError_ = "TelemetryLog: database not initialized";
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    const char* sql = "DELETE FROM telemetry WHERE created_at < ?";
    if (sqlite3_prepare_v2(db_->handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        lastError_ = wxString::FromUTF8(sqlite3_errmsg(db_->handle()));
        return false;
    }

    sqlite3_bind_text(stmt, 1, isoDateTime.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) lastError_ = wxString::FromUTF8(sqlite3_errmsg(db_->handle()));
    sqlite3_finalize(stmt);
    return ok;
}
