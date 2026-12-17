#include "data/ModeRepository.h"

namespace {

void fillMode(sqlite3_stmt* stmt, Mode& m) {
    m.id         = sqlite3_column_int(stmt, 0);
    const unsigned char* n = sqlite3_column_text(stmt, 1);
    m.name       = n ? reinterpret_cast<const char*>(n) : "";
    m.sort_order = sqlite3_column_int(stmt, 2);
    m.hidden     = sqlite3_column_int(stmt, 3) != 0;
    m.extra_tab  = sqlite3_column_int(stmt, 4);
    const unsigned char* nt = sqlite3_column_text(stmt, 5);
    m.notes      = nt ? reinterpret_cast<const char*>(nt) : "";
    const unsigned char* c = sqlite3_column_text(stmt, 6);
    m.created_at = c ? reinterpret_cast<const char*>(c) : "";
}

const char* kSelectCols =
    "SELECT id, name, sort_order, hidden, extra_tab, notes, created_at FROM modes ";

} // namespace

bool ModeRepository::listAll(std::vector<Mode>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY sort_order, name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Mode m;
        fillMode(stmt, m);
        out.push_back(m);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool ModeRepository::listVisible(std::vector<Mode>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE hidden=0 ORDER BY sort_order, name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Mode m;
        fillMode(stmt, m);
        out.push_back(m);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool ModeRepository::getById(int id, Mode& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillMode(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool ModeRepository::insert(Mode& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO modes (name, sort_order, hidden, extra_tab, notes) "
        "VALUES (?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, out.sort_order);
    sqlite3_bind_int (stmt, 3, out.hidden ? 1 : 0);
    sqlite3_bind_int (stmt, 4, out.extra_tab);
    sqlite3_bind_text(stmt, 5, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool ModeRepository::update(const Mode& m) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE modes SET name=?, sort_order=?, hidden=?, extra_tab=?, notes=? "
        "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, m.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, m.sort_order);
    sqlite3_bind_int (stmt, 3, m.hidden ? 1 : 0);
    sqlite3_bind_int (stmt, 4, m.extra_tab);
    sqlite3_bind_text(stmt, 5, m.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 6, m.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool ModeRepository::hide(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE modes SET hidden=1 WHERE id=?";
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

bool ModeRepository::setOrder(const std::vector<int>& orderedIds) {
    if (!db_.exec("BEGIN")) {
        last_error_ = db_.lastError();
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_.handle(),
                           "UPDATE modes SET sort_order=? WHERE id=?",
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
