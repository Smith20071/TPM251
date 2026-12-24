#include <algorithm>
#include "data/TelemetryRepository.h"

namespace {

void fillPoint(sqlite3_stmt* stmt, TelemetryPoint& p) {
    p.id         = sqlite3_column_int64(stmt, 0);
    p.device_id  = sqlite3_column_int(stmt, 1);
    const unsigned char* t = sqlite3_column_text(stmt, 2);
    p.created_at = t ? reinterpret_cast<const char*>(t) : "";
    p.temp       = sqlite3_column_double(stmt, 3);

    if (sqlite3_column_type(stmt, 4) == SQLITE_NULL) {
        p.setpoint     = 0.0;
        p.has_setpoint = false;
    } else {
        p.setpoint     = sqlite3_column_double(stmt, 4);
        p.has_setpoint = true;
    }

    if (sqlite3_column_type(stmt, 5) == SQLITE_NULL) {
        p.output     = 0;
        p.has_output = false;
    } else {
        p.output     = sqlite3_column_int(stmt, 5);
        p.has_output = true;
    }

    if (sqlite3_column_type(stmt, 6) == SQLITE_NULL) {
        p.target_setpoint     = 0.0;
        p.has_target_setpoint = false;
    } else {
        p.target_setpoint     = sqlite3_column_double(stmt, 6);
        p.has_target_setpoint = true;
    }
    p.pid_test_no = sqlite3_column_int(stmt, 7);
    if (sqlite3_column_type(stmt, 8) == SQLITE_NULL) {
        p.mode = -1;
        p.has_mode = false;
    } else {
        p.mode = sqlite3_column_int(stmt, 8);
        p.has_mode = true;
    }
    p.program = sqlite3_column_type(stmt, 9) == SQLITE_NULL ? 0 : sqlite3_column_int(stmt, 9);
    p.step    = sqlite3_column_type(stmt, 10) == SQLITE_NULL ? 0 : sqlite3_column_int(stmt, 10);
}

const char* kSelectCols =
    "SELECT id, device_id, created_at, temp, setpoint, output, target_setpoint, pid_test_no, mode, program, step FROM telemetry ";

} // namespace

bool TelemetryRepository::loadRange(int deviceId,
                                    const std::string& from,
                                    const std::string& to,
                                    int limit,
                                    std::vector<TelemetryPoint>& out) {
    out.clear();
    if (limit <= 0) limit = 10000;

    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols)
        + "WHERE device_id = ? AND created_at >= ? AND created_at <= ? "
          "ORDER BY created_at ASC LIMIT ?";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int (stmt, 1, deviceId);
    sqlite3_bind_text(stmt, 2, from.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, to.c_str(),   -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 4, limit);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        TelemetryPoint p;
        fillPoint(stmt, p);
        out.push_back(std::move(p));
    }
    sqlite3_finalize(stmt);
    return true;
}

bool TelemetryRepository::loadLast(int deviceId, int limit,
                                   std::vector<TelemetryPoint>& out) {
    out.clear();
    if (limit <= 0) limit = 10000;

    sqlite3_stmt* stmt = nullptr;
    // Берём последние N (DESC), потом разворачиваем в памяти, чтобы получить ASC
    std::string sql = std::string(kSelectCols)
        + "WHERE device_id = ? ORDER BY created_at DESC LIMIT ?";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, deviceId);
    sqlite3_bind_int(stmt, 2, limit);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        TelemetryPoint p;
        fillPoint(stmt, p);
        out.push_back(std::move(p));
    }
    sqlite3_finalize(stmt);

    std::reverse(out.begin(), out.end());
    return true;
}

bool TelemetryRepository::getTimeRange(int deviceId,
                                       std::string& first,
                                       std::string& last) {
    first.clear();
    last.clear();

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT MIN(created_at), MAX(created_at) FROM telemetry WHERE device_id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, deviceId);

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* a = sqlite3_column_text(stmt, 0);
        const unsigned char* b = sqlite3_column_text(stmt, 1);
        if (a) first = reinterpret_cast<const char*>(a);
        if (b) last  = reinterpret_cast<const char*>(b);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool TelemetryRepository::count(int deviceId, int& out) {
    out = 0;

    sqlite3_stmt* stmt = nullptr;
    const char* sql = "SELECT COUNT(*) FROM telemetry WHERE device_id = ?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, deviceId);

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return true;
}
