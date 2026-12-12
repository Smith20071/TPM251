#include "data/RouteRepository.h"

namespace {

void fillRoute(sqlite3_stmt* stmt, Route& r) {
    r.id          = sqlite3_column_int(stmt, 0);

    const unsigned char* n = sqlite3_column_text(stmt, 1);
    r.name        = n ? reinterpret_cast<const char*>(n) : "";

    r.material_id = sqlite3_column_int(stmt, 2);
    r.hard_target = sqlite3_column_int(stmt, 3);

    if (sqlite3_column_type(stmt, 4) == SQLITE_NULL) r.thickness = 0.0;
    else r.thickness = sqlite3_column_double(stmt, 4);

    if (sqlite3_column_type(stmt, 5) == SQLITE_NULL) r.mode1_id = 0;
    else r.mode1_id = sqlite3_column_int(stmt, 5);
    if (sqlite3_column_type(stmt, 6) == SQLITE_NULL) r.mode2_id = 0;
    else r.mode2_id = sqlite3_column_int(stmt, 6);
    if (sqlite3_column_type(stmt, 7) == SQLITE_NULL) r.mode3_id = 0;
    else r.mode3_id = sqlite3_column_int(stmt, 7);

    if (sqlite3_column_type(stmt, 8) == SQLITE_NULL) r.part1_id = 0;
    else r.part1_id = sqlite3_column_int(stmt, 8);
    if (sqlite3_column_type(stmt, 9) == SQLITE_NULL) r.part2_id = 0;
    else r.part2_id = sqlite3_column_int(stmt, 9);
    if (sqlite3_column_type(stmt, 10) == SQLITE_NULL) r.part3_id = 0;
    else r.part3_id = sqlite3_column_int(stmt, 10);

    const unsigned char* nt = sqlite3_column_text(stmt, 11);
    r.notes       = nt ? reinterpret_cast<const char*>(nt) : "";

    const unsigned char* c = sqlite3_column_text(stmt, 12);
    r.created_at  = c ? reinterpret_cast<const char*>(c) : "";

    const unsigned char* u = sqlite3_column_text(stmt, 13);
    r.updated_at  = u ? reinterpret_cast<const char*>(u) : "";

    // JOIN-имена
    const unsigned char* mn = sqlite3_column_text(stmt, 14);
    r.material_name = mn ? reinterpret_cast<const char*>(mn) : "";

    const unsigned char* m1 = sqlite3_column_text(stmt, 15);
    r.mode1_name = m1 ? reinterpret_cast<const char*>(m1) : "";
    const unsigned char* m2 = sqlite3_column_text(stmt, 16);
    r.mode2_name = m2 ? reinterpret_cast<const char*>(m2) : "";
    const unsigned char* m3 = sqlite3_column_text(stmt, 17);
    r.mode3_name = m3 ? reinterpret_cast<const char*>(m3) : "";

    const unsigned char* p1 = sqlite3_column_text(stmt, 18);
    r.part1_name = p1 ? reinterpret_cast<const char*>(p1) : "";
    const unsigned char* p2 = sqlite3_column_text(stmt, 19);
    r.part2_name = p2 ? reinterpret_cast<const char*>(p2) : "";
    const unsigned char* p3 = sqlite3_column_text(stmt, 20);
    r.part3_name = p3 ? reinterpret_cast<const char*>(p3) : "";
}

const char* kSelectWithJoins =
    "SELECT r.id, r.name, r.material_id, r.hard_target, r.thickness, "
    "       r.mode1_id, r.mode2_id, r.mode3_id, "
    "       r.part1_id, r.part2_id, r.part3_id, "
    "       r.notes, r.created_at, r.updated_at, "
    "       m.name, mo1.name, mo2.name, mo3.name, "
    "       p1.name, p2.name, p3.name "
    "FROM routes r "
    "LEFT JOIN materials m   ON r.material_id = m.id "
    "LEFT JOIN modes     mo1 ON r.mode1_id   = mo1.id "
    "LEFT JOIN modes     mo2 ON r.mode2_id   = mo2.id "
    "LEFT JOIN modes     mo3 ON r.mode3_id   = mo3.id "
    "LEFT JOIN parts     p1  ON r.part1_id   = p1.id "
    "LEFT JOIN parts     p2  ON r.part2_id   = p2.id "
    "LEFT JOIN parts     p3  ON r.part3_id   = p3.id ";

} // namespace

bool RouteRepository::listAll(std::vector<Route>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "ORDER BY r.material_id, r.name";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Route r;
        fillRoute(stmt, r);
        out.push_back(r);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool RouteRepository::listByMaterial(int materialId, std::vector<Route>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "WHERE r.material_id = ? ORDER BY r.name";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Route r;
        fillRoute(stmt, r);
        out.push_back(r);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool RouteRepository::getById(int id, Route& out) {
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

bool RouteRepository::countByPart(int partId, int& out) {
    out = 0;
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT COUNT(*) FROM routes "
        "WHERE part1_id = ? OR part2_id = ? OR part3_id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, partId);
    sqlite3_bind_int(stmt, 2, partId);
    sqlite3_bind_int(stmt, 3, partId);

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool RouteRepository::insert(Route& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO routes "
        "(name, material_id, hard_target, thickness, "
        " mode1_id, mode2_id, mode3_id, "
        " part1_id, part2_id, part3_id, notes) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, out.material_id);
    sqlite3_bind_int(stmt, 3, out.hard_target);

    if (out.thickness > 0.0) sqlite3_bind_double(stmt, 4, out.thickness);
    else                     sqlite3_bind_null(stmt, 4);

    if (out.mode1_id > 0) sqlite3_bind_int(stmt, 5, out.mode1_id);
    else                  sqlite3_bind_null(stmt, 5);
    if (out.mode2_id > 0) sqlite3_bind_int(stmt, 6, out.mode2_id);
    else                  sqlite3_bind_null(stmt, 6);
    if (out.mode3_id > 0) sqlite3_bind_int(stmt, 7, out.mode3_id);
    else                  sqlite3_bind_null(stmt, 7);

    if (out.part1_id > 0) sqlite3_bind_int(stmt, 8, out.part1_id);
    else                  sqlite3_bind_null(stmt, 8);
    if (out.part2_id > 0) sqlite3_bind_int(stmt, 9, out.part2_id);
    else                  sqlite3_bind_null(stmt, 9);
    if (out.part3_id > 0) sqlite3_bind_int(stmt, 10, out.part3_id);
    else                  sqlite3_bind_null(stmt, 10);

    sqlite3_bind_text(stmt, 11, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool RouteRepository::update(const Route& r) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE routes SET "
        "  name=?, material_id=?, hard_target=?, thickness=?, "
        "  mode1_id=?, mode2_id=?, mode3_id=?, "
        "  part1_id=?, part2_id=?, part3_id=?, notes=?, "
        "  updated_at=datetime('now','localtime') "
        "WHERE id=?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_text(stmt, 1, r.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, r.material_id);
    sqlite3_bind_int(stmt, 3, r.hard_target);

    if (r.thickness > 0.0) sqlite3_bind_double(stmt, 4, r.thickness);
    else                   sqlite3_bind_null(stmt, 4);

    if (r.mode1_id > 0) sqlite3_bind_int(stmt, 5, r.mode1_id);
    else                sqlite3_bind_null(stmt, 5);
    if (r.mode2_id > 0) sqlite3_bind_int(stmt, 6, r.mode2_id);
    else                sqlite3_bind_null(stmt, 6);
    if (r.mode3_id > 0) sqlite3_bind_int(stmt, 7, r.mode3_id);
    else                sqlite3_bind_null(stmt, 7);

    if (r.part1_id > 0) sqlite3_bind_int(stmt, 8, r.part1_id);
    else                sqlite3_bind_null(stmt, 8);
    if (r.part2_id > 0) sqlite3_bind_int(stmt, 9, r.part2_id);
    else                sqlite3_bind_null(stmt, 9);
    if (r.part3_id > 0) sqlite3_bind_int(stmt, 10, r.part3_id);
    else                sqlite3_bind_null(stmt, 10);

    sqlite3_bind_text(stmt, 11, r.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 12, r.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool RouteRepository::remove(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "DELETE FROM routes WHERE id = ?";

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