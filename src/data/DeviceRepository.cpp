#include "data/DeviceRepository.h"

namespace {

void fillDevice(sqlite3_stmt* stmt, Device& d) {
    d.id         = sqlite3_column_int(stmt, 0);
    
    const unsigned char* n = sqlite3_column_text(stmt, 1);
    d.name       = n ? reinterpret_cast<const char*>(n) : "";
    
    const unsigned char* h = sqlite3_column_text(stmt, 2);
    d.host       = h ? reinterpret_cast<const char*>(h) : "";
    
    d.port       = sqlite3_column_int(stmt, 3);
    d.addr       = sqlite3_column_int(stmt, 4);
    d.enable     = sqlite3_column_int(stmt, 5) != 0;
    d.sort_order = sqlite3_column_int(stmt, 6);
    
    const unsigned char* nt = sqlite3_column_text(stmt, 7);
    d.notes      = nt ? reinterpret_cast<const char*>(nt) : "";

    // last_part_id: NULL -> 0
    if (sqlite3_column_type(stmt, 8) == SQLITE_NULL)
        d.last_part_id = 0;
    else
        d.last_part_id = sqlite3_column_int(stmt, 8);
    
    const unsigned char* u = sqlite3_column_text(stmt, 9);
    d.updated_at = u ? reinterpret_cast<const char*>(u) : "";

    // connection_id: NULL -> 0 (канал не настроен)
    if (sqlite3_column_type(stmt, 10) == SQLITE_NULL)
        d.connection_id = 0;
    else
        d.connection_id = sqlite3_column_int(stmt, 10);

    d.service = sqlite3_column_int(stmt, 11) != 0;
    d.recovery_sec = sqlite3_column_int(stmt, 12);
    d.max_temp = sqlite3_column_double(stmt, 13);
    d.pid_test_no = sqlite3_column_int(stmt, 14);
    d.pid_setpoint = sqlite3_column_double(stmt, 15);
    d.pid_hys = sqlite3_column_double(stmt, 16);
    d.pid_thp = sqlite3_column_double(stmt, 17);
    d.pid_tl = sqlite3_column_double(stmt, 18);
    d.pid_max_time_min = sqlite3_column_int(stmt, 19);
    d.pid_min_cycles = sqlite3_column_int(stmt, 20);
    d.pid_auto_cycles = sqlite3_column_int(stmt, 21) != 0;
    d.pid_preheat_enabled = sqlite3_column_int(stmt, 22) != 0;
    d.pid_preheat_temp = sqlite3_column_double(stmt, 23);
    d.pid_preheat_ramp_min = sqlite3_column_int(stmt, 24);
    d.pid_preheat_hold_min = sqlite3_column_int(stmt, 25);
    const unsigned char* lr = sqlite3_column_text(stmt, 26);
    d.pid_last_result = lr ? reinterpret_cast<const char*>(lr) : "";
    d.warmup_temp = sqlite3_column_int(stmt, 27);
    d.warmup_ramp_min = sqlite3_column_int(stmt, 28);
    d.warmup_hold_min = sqlite3_column_int(stmt, 29);
    d.warmup_extra_min = sqlite3_column_int(stmt, 30);
    d.warmup_slot = sqlite3_column_int(stmt, 31);
    d.warmup_ready_min = sqlite3_column_int(stmt, 32);
}

const char* kSelectCols =
    "SELECT id, name, host, port, addr, enable, sort_order, notes, "
    "       last_part_id, updated_at, connection_id, service, recovery_sec, "
    "       max_temp, pid_test_no, pid_setpoint, pid_hys, pid_thp, pid_tl, "
    "       pid_max_time_min, pid_min_cycles, pid_auto_cycles, "
    "       pid_preheat_enabled, pid_preheat_temp, pid_preheat_ramp_min, pid_preheat_hold_min, "
    "       pid_last_result, warmup_temp, warmup_ramp_min, warmup_hold_min, "
    "       warmup_extra_min, warmup_slot, warmup_ready_min "
    "FROM devices ";

} // namespace

bool DeviceRepository::listAll(std::vector<Device>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY sort_order, id";
    
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Device d;
        fillDevice(stmt, d);
        out.push_back(d);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool DeviceRepository::getById(int id, Device& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE id = ?";
    
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillDevice(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool DeviceRepository::update(const Device& d) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE devices SET "
        "  name = ?, host = ?, port = ?, addr = ?, connection_id = ?, "
        "  enable = ?, sort_order = ?, notes = ?, "
        "  last_part_id = ?, service = ?, recovery_sec = ?, "
        "  max_temp = ?, pid_setpoint = ?, pid_hys = ?, pid_thp = ?, pid_tl = ?, "
        "  pid_max_time_min = ?, pid_min_cycles = ?, pid_auto_cycles = ?, "
        "  pid_preheat_enabled = ?, pid_preheat_temp = ?, "
        "  pid_preheat_ramp_min = ?, pid_preheat_hold_min = ?, "
        "  warmup_temp = ?, warmup_ramp_min = ?, warmup_hold_min = ?, "
        "  warmup_extra_min = ?, warmup_slot = ?, warmup_ready_min = ?, "
        "  updated_at = datetime('now','localtime') "
        "WHERE id = ?";
        
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    
    sqlite3_bind_text(stmt, 1, d.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, d.host.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 3, d.port);
    sqlite3_bind_int (stmt, 4, d.addr);

    if (d.connection_id > 0)
        sqlite3_bind_int(stmt, 5, d.connection_id);
    else
        sqlite3_bind_null(stmt, 5);

    sqlite3_bind_int (stmt, 6, d.enable ? 1 : 0);
    sqlite3_bind_int (stmt, 7, d.sort_order);
    sqlite3_bind_text(stmt, 8, d.notes.c_str(), -1, SQLITE_TRANSIENT);

    // last_part_id: 0 -> NULL
    if (d.last_part_id > 0)
        sqlite3_bind_int(stmt, 9, d.last_part_id);
    else
        sqlite3_bind_null(stmt, 9);

    sqlite3_bind_int (stmt, 10, d.service ? 1 : 0);
    sqlite3_bind_int (stmt, 11, d.recovery_sec);
    sqlite3_bind_double(stmt, 12, d.max_temp);
    sqlite3_bind_double(stmt, 13, d.pid_setpoint);
    sqlite3_bind_double(stmt, 14, d.pid_hys);
    sqlite3_bind_double(stmt, 15, d.pid_thp);
    sqlite3_bind_double(stmt, 16, d.pid_tl);
    sqlite3_bind_int (stmt, 17, d.pid_max_time_min);
    sqlite3_bind_int (stmt, 18, d.pid_min_cycles);
    sqlite3_bind_int (stmt, 19, d.pid_auto_cycles ? 1 : 0);
    sqlite3_bind_int (stmt, 20, d.pid_preheat_enabled ? 1 : 0);
    sqlite3_bind_double(stmt, 21, d.pid_preheat_temp);
    sqlite3_bind_int (stmt, 22, d.pid_preheat_ramp_min);
    sqlite3_bind_int (stmt, 23, d.pid_preheat_hold_min);
    sqlite3_bind_int (stmt, 24, d.warmup_temp);
    sqlite3_bind_int (stmt, 25, d.warmup_ramp_min);
    sqlite3_bind_int (stmt, 26, d.warmup_hold_min);
    sqlite3_bind_int (stmt, 27, d.warmup_extra_min);
    sqlite3_bind_int (stmt, 28, d.warmup_slot);
    sqlite3_bind_int (stmt, 29, d.warmup_ready_min);
    sqlite3_bind_int (stmt, 30, d.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    
    return ok;
}

bool DeviceRepository::setService(int id, bool service) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE devices SET service = ? WHERE id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, service ? 1 : 0);
    sqlite3_bind_int(stmt, 2, id);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool DeviceRepository::incrementPidTestNo(int id, int& newNo) {
    newNo = 0;
    char* err = nullptr;
    if (sqlite3_exec(db_.handle(), "BEGIN IMMEDIATE", nullptr, nullptr, &err) != SQLITE_OK) {
        if (err) sqlite3_free(err);
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    bool ok = false;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_.handle(),
            "UPDATE devices SET pid_test_no = pid_test_no + 1 WHERE id = ?",
            -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, id);
        ok = (sqlite3_step(stmt) == SQLITE_DONE) && (sqlite3_changes(db_.handle()) == 1);
        sqlite3_finalize(stmt);
    }
    if (ok &&
        sqlite3_prepare_v2(db_.handle(),
            "SELECT pid_test_no FROM devices WHERE id = ?",
            -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, id);
        if (sqlite3_step(stmt) == SQLITE_ROW) newNo = sqlite3_column_int(stmt, 0);
        else ok = false;
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }

    if (ok) {
        sqlite3_exec(db_.handle(), "COMMIT", nullptr, nullptr, nullptr);
    } else {
        last_error_ = sqlite3_errmsg(db_.handle());
        sqlite3_exec(db_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
        newNo = 0;
    }
    return ok;
}

bool DeviceRepository::setPidLastResult(int id, const std::string& text) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE devices SET pid_last_result = ? WHERE id = ?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, text.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, id);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}
