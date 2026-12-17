#include "data/MaterialRepository.h"

namespace {

void fillMaterial(sqlite3_stmt* stmt, Material& m) {
    m.id         = sqlite3_column_int(stmt, 0);

    const unsigned char* n = sqlite3_column_text(stmt, 1);
    m.name       = n ? reinterpret_cast<const char*>(n) : "";

    const unsigned char* g = sqlite3_column_text(stmt, 2);
    m.gost       = g ? reinterpret_cast<const char*>(g) : "";

    const unsigned char* gr = sqlite3_column_text(stmt, 3);
    m.group_name = gr ? reinterpret_cast<const char*>(gr) : "";

    m.sort_order = sqlite3_column_int(stmt, 4);
    m.hidden     = sqlite3_column_int(stmt, 5) != 0;

    const unsigned char* nt = sqlite3_column_text(stmt, 6);
    m.notes      = nt ? reinterpret_cast<const char*>(nt) : "";

    const unsigned char* c = sqlite3_column_text(stmt, 7);
    m.created_at = c ? reinterpret_cast<const char*>(c) : "";
}

const char* kSelectCols =
    "SELECT id, name, gost, group_name, sort_order, hidden, notes, created_at "
    "FROM materials ";

} // namespace

bool MaterialRepository::listAll(std::vector<Material>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY sort_order, name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Material m;
        fillMaterial(stmt, m);
        out.push_back(m);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool MaterialRepository::listVisible(std::vector<Material>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE hidden=0 ORDER BY sort_order, name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Material m;
        fillMaterial(stmt, m);
        out.push_back(m);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool MaterialRepository::getById(int id, Material& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillMaterial(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool MaterialRepository::insert(Material& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO materials (name, gost, group_name, sort_order, hidden, notes) "
        "VALUES (?, ?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);

    if (out.gost.empty()) sqlite3_bind_null(stmt, 2);
    else sqlite3_bind_text(stmt, 2, out.gost.c_str(), -1, SQLITE_TRANSIENT);

    if (out.group_name.empty()) sqlite3_bind_null(stmt, 3);
    else sqlite3_bind_text(stmt, 3, out.group_name.c_str(), -1, SQLITE_TRANSIENT);

    sqlite3_bind_int (stmt, 4, out.sort_order);
    sqlite3_bind_int (stmt, 5, out.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 6, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool MaterialRepository::update(const Material& m) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE materials SET "
        "  name=?, gost=?, group_name=?, sort_order=?, hidden=?, notes=? "
        "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, m.name.c_str(), -1, SQLITE_TRANSIENT);

    if (m.gost.empty()) sqlite3_bind_null(stmt, 2);
    else sqlite3_bind_text(stmt, 2, m.gost.c_str(), -1, SQLITE_TRANSIENT);

    if (m.group_name.empty()) sqlite3_bind_null(stmt, 3);
    else sqlite3_bind_text(stmt, 3, m.group_name.c_str(), -1, SQLITE_TRANSIENT);

    sqlite3_bind_int (stmt, 4, m.sort_order);
    sqlite3_bind_int (stmt, 5, m.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 6, m.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 7, m.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool MaterialRepository::hide(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE materials SET hidden=1 WHERE id=?";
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

bool MaterialRepository::setOrder(const std::vector<int>& orderedIds) {
    // Порядок меняется целиком: всем переданным записям — номера 1..N
    if (!db_.exec("BEGIN")) {
        last_error_ = db_.lastError();
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_.handle(),
                           "UPDATE materials SET sort_order=? WHERE id=?",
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
