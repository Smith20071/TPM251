#include "data/DefaultRouteRepository.h"

namespace {

void fillRoute(sqlite3_stmt* stmt, DefaultRoute& r) {
    r.id = sqlite3_column_int(stmt, 0);

    const unsigned char* n = sqlite3_column_text(stmt, 1);
    r.name = n ? reinterpret_cast<const char*>(n) : "";

    r.material_id = sqlite3_column_int(stmt, 2);
    r.hard_min    = sqlite3_column_int(stmt, 3);
    r.hard_max    = sqlite3_column_int(stmt, 4);
    r.op1_id      = sqlite3_column_int(stmt, 5);
    r.op2_id      = sqlite3_column_int(stmt, 6);
    r.op3_id      = sqlite3_column_int(stmt, 7);

    const unsigned char* p = sqlite3_column_text(stmt, 8);
    r.purpose = p ? reinterpret_cast<const char*>(p) : "";

    const unsigned char* nt = sqlite3_column_text(stmt, 9);
    r.notes = nt ? reinterpret_cast<const char*>(nt) : "";

    r.hidden = sqlite3_column_int(stmt, 10) != 0;

    const unsigned char* c = sqlite3_column_text(stmt, 11);
    r.created_at = c ? reinterpret_cast<const char*>(c) : "";

    // JOIN-имена (если есть)
    const unsigned char* mn = sqlite3_column_text(stmt, 12);
    r.material_name = mn ? reinterpret_cast<const char*>(mn) : "";

    const unsigned char* o1 = sqlite3_column_text(stmt, 13);
    r.op1_name = o1 ? reinterpret_cast<const char*>(o1) : "";

    const unsigned char* o2 = sqlite3_column_text(stmt, 14);
    r.op2_name = o2 ? reinterpret_cast<const char*>(o2) : "";

    const unsigned char* o3 = sqlite3_column_text(stmt, 15);
    r.op3_name = o3 ? reinterpret_cast<const char*>(o3) : "";
}

const char* kSelectWithJoins =
    "SELECT r.id, r.name, r.material_id, r.hard_min, r.hard_max, "
    "       r.op1_id, r.op2_id, r.op3_id, r.purpose, r.notes, r.hidden, "
    "       r.created_at, "
    "       m.name, o1.name, o2.name, o3.name "
    "FROM default_routes r "
    "LEFT JOIN materials m  ON r.material_id = m.id "
    "LEFT JOIN defaults  o1 ON r.op1_id     = o1.id "
    "LEFT JOIN defaults  o2 ON r.op2_id     = o2.id "
    "LEFT JOIN defaults  o3 ON r.op3_id     = o3.id ";

} // namespace

bool DefaultRouteRepository::listAll(std::vector<DefaultRoute>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) +
                      "ORDER BY r.material_id, (r.hard_min + r.hard_max) / 2";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        DefaultRoute r;
        fillRoute(stmt, r);
        out.push_back(r);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool DefaultRouteRepository::listByMaterial(int materialId,
                                            std::vector<DefaultRoute>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) +
                      "WHERE r.material_id = ? AND r.hidden = 0 "
                      "ORDER BY (r.hard_min + r.hard_max) / 2";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        DefaultRoute r;
        fillRoute(stmt, r);
        out.push_back(r);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool DefaultRouteRepository::getById(int id, DefaultRoute& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "WHERE r.id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);

    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillRoute(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool DefaultRouteRepository::insert(DefaultRoute& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO default_routes "
        "(name, material_id, hard_min, hard_max, op1_id, op2_id, op3_id, "
        " purpose, notes, hidden) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, out.material_id);
    sqlite3_bind_int(stmt, 3, out.hard_min);
    sqlite3_bind_int(stmt, 4, out.hard_max);
    sqlite3_bind_int(stmt, 5, out.op1_id);

    if (out.op2_id > 0) sqlite3_bind_int(stmt, 6, out.op2_id);
    else                sqlite3_bind_null(stmt, 6);

    if (out.op3_id > 0) sqlite3_bind_int(stmt, 7, out.op3_id);
    else                sqlite3_bind_null(stmt, 7);

    sqlite3_bind_text(stmt, 8, out.purpose.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, out.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 10, out.hidden ? 1 : 0);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool DefaultRouteRepository::update(const DefaultRoute& r) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE default_routes SET "
        "  name=?, material_id=?, hard_min=?, hard_max=?, "
        "  op1_id=?, op2_id=?, op3_id=?, purpose=?, notes=?, hidden=? "
        "WHERE id=?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_text(stmt, 1, r.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, r.material_id);
    sqlite3_bind_int(stmt, 3, r.hard_min);
    sqlite3_bind_int(stmt, 4, r.hard_max);
    sqlite3_bind_int(stmt, 5, r.op1_id);

    if (r.op2_id > 0) sqlite3_bind_int(stmt, 6, r.op2_id);
    else              sqlite3_bind_null(stmt, 6);

    if (r.op3_id > 0) sqlite3_bind_int(stmt, 7, r.op3_id);
    else              sqlite3_bind_null(stmt, 7);

    sqlite3_bind_text(stmt, 8, r.purpose.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, r.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 10, r.hidden ? 1 : 0);
    sqlite3_bind_int(stmt, 11, r.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool DefaultRouteRepository::hide(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE default_routes SET hidden=1 WHERE id=?";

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