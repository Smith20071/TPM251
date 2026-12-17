#include "data/CoolingRepository.h"

namespace {

void fillCooling(sqlite3_stmt* stmt, Cooling& c) {
    c.id         = sqlite3_column_int(stmt, 0);
    const unsigned char* n = sqlite3_column_text(stmt, 1);
    c.name       = n ? reinterpret_cast<const char*>(n) : "";
    c.sort_order = sqlite3_column_int(stmt, 2);
    c.hidden     = sqlite3_column_int(stmt, 3) != 0;
    const unsigned char* nt = sqlite3_column_text(stmt, 4);
    c.notes      = nt ? reinterpret_cast<const char*>(nt) : "";
    const unsigned char* cr = sqlite3_column_text(stmt, 5);
    c.created_at = cr ? reinterpret_cast<const char*>(cr) : "";
}

const char* kSelectCols =
    "SELECT id, name, sort_order, hidden, notes, created_at FROM cooling ";

} // namespace

bool CoolingRepository::listAll(std::vector<Cooling>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY sort_order, name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Cooling c;
        fillCooling(stmt, c);
        out.push_back(c);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool CoolingRepository::listVisible(std::vector<Cooling>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE hidden=0 ORDER BY sort_order, name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Cooling c;
        fillCooling(stmt, c);
        out.push_back(c);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool CoolingRepository::getById(int id, Cooling& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillCooling(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool CoolingRepository::insert(Cooling& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO cooling (name, sort_order, hidden, notes) VALUES (?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, out.sort_order);
    sqlite3_bind_int (stmt, 3, out.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 4, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool CoolingRepository::update(const Cooling& c) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE cooling SET name=?, sort_order=?, hidden=?, notes=? WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, c.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, c.sort_order);
    sqlite3_bind_int (stmt, 3, c.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 4, c.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 5, c.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool CoolingRepository::hide(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE cooling SET hidden=1 WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool CoolingRepository::setOrder(const std::vector<int>& orderedIds) {
    if (!db_.exec("BEGIN")) {
        last_error_ = db_.lastError();
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_.handle(),
                           "UPDATE cooling SET sort_order=? WHERE id=?",
                           -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        db_.exec("ROLLBACK");
        return false;
    }

    for (size_t i = 0; i < orderedIds.size(); ++i) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        sqlite3_bind_int(stmt, 1, static_cast<int>(i) + 1);
        sqlite3_bind_int(stmt, 2, orderedIds[i]);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            last_error_ = sqlite3_errmsg(db_.handle());
            sqlite3_finalize(stmt);
            db_.exec("ROLLBACK");
            return false;
        }
    }
    sqlite3_finalize(stmt);

    if (!db_.exec("COMMIT")) {
        last_error_ = db_.lastError();
        db_.exec("ROLLBACK");
        return false;
    }
    return true;
}
