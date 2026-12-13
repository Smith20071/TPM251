#include "data/PartRepository.h"

namespace {

void fillPart(sqlite3_stmt* stmt, Part& p) {
    p.id          = sqlite3_column_int(stmt, 0);
    const unsigned char* n = sqlite3_column_text(stmt, 1);
    p.name        = n ? reinterpret_cast<const char*>(n) : "";
    p.material_id = sqlite3_column_int(stmt, 2);
    p.mode_id     = sqlite3_column_int(stmt, 3);
    p.cooling_id  = sqlite3_column_int(stmt, 4);
    // thickness: NULL -> 0.0
    if (sqlite3_column_type(stmt, 5) == SQLITE_NULL)
        p.thickness = 0.0;
    else
        p.thickness = sqlite3_column_double(stmt, 5);
    const unsigned char* nt = sqlite3_column_text(stmt, 6);
    p.notes       = nt ? reinterpret_cast<const char*>(nt) : "";
    const unsigned char* c = sqlite3_column_text(stmt, 7);
    p.created_at  = c ? reinterpret_cast<const char*>(c) : "";
    const unsigned char* u = sqlite3_column_text(stmt, 8);
    p.updated_at  = u ? reinterpret_cast<const char*>(u) : "";
    const unsigned char* mn = sqlite3_column_text(stmt, 9);
    p.material_name = mn ? reinterpret_cast<const char*>(mn) : "";
    const unsigned char* md = sqlite3_column_text(stmt, 10);
    p.mode_name     = md ? reinterpret_cast<const char*>(md) : "";
    const unsigned char* cl = sqlite3_column_text(stmt, 11);
    p.cooling_name  = cl ? reinterpret_cast<const char*>(cl) : "";
    p.hidden        = sqlite3_column_int(stmt, 12) != 0;
}

const char* kSelectWithJoins =
    "SELECT p.id, p.name, p.material_id, p.mode_id, p.cooling_id, "
    "       p.thickness, p.notes, p.created_at, p.updated_at, "
    "       m.name, mo.name, c.name, p.hidden "
    "FROM parts p "
    "LEFT JOIN materials m  ON p.material_id = m.id "
    "LEFT JOIN modes     mo ON p.mode_id     = mo.id "
    "LEFT JOIN cooling   c  ON p.cooling_id  = c.id ";

} // namespace

bool PartRepository::loadSteps(int part_id, std::vector<Step>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT id, number, temp, rate_min, hold_min "
        "FROM steps WHERE part_id=? ORDER BY number";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, part_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Step s;
        s.id       = sqlite3_column_int(stmt, 0);
        s.number   = sqlite3_column_int(stmt, 1);
        s.temp     = sqlite3_column_int(stmt, 2);
        s.rate_min = sqlite3_column_int(stmt, 3);
        s.hold_min = sqlite3_column_int(stmt, 4);
        out.push_back(s);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool PartRepository::replaceSteps(int part_id, const std::vector<Step>& steps) {
    // Удаляем старые
    {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_.handle(),
                "DELETE FROM steps WHERE part_id=?",
                -1, &stmt, nullptr) != SQLITE_OK) {
            last_error_ = sqlite3_errmsg(db_.handle());
            return false;
        }
        sqlite3_bind_int(stmt, 1, part_id);
        bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
        if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
        sqlite3_finalize(stmt);
        if (!ok) return false;
    }

    // Вставляем новые
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO steps (part_id, number, temp, rate_min, hold_min) "
        "VALUES (?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    for (const auto& s : steps) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        sqlite3_bind_int(stmt, 1, part_id);
        sqlite3_bind_int(stmt, 2, s.number);
        sqlite3_bind_int(stmt, 3, s.temp);
        sqlite3_bind_int(stmt, 4, s.rate_min);
        sqlite3_bind_int(stmt, 5, s.hold_min);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            last_error_ = sqlite3_errmsg(db_.handle());
            sqlite3_finalize(stmt);
            return false;
        }
    }
    sqlite3_finalize(stmt);
    return true;
}

bool PartRepository::listAll(std::vector<Part>& out, bool includeHidden) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins)
                    + (includeHidden ? "" : "WHERE p.hidden = 0 ")
                    + "ORDER BY p.name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Part p;
        fillPart(stmt, p);
        out.push_back(std::move(p));
    }
    sqlite3_finalize(stmt);

    for (auto& p : out) {
        if (!loadSteps(p.id, p.steps)) return false;
    }
    return true;
}

bool PartRepository::getById(int id, Part& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "WHERE p.id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillPart(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    if (!found) return false;
    return loadSteps(out.id, out.steps);
}

bool PartRepository::insert(Part& out) {
    if (!db_.exec("BEGIN")) return false;

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO parts (name, material_id, mode_id, cooling_id, thickness, notes) "
        "VALUES (?, ?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        db_.exec("ROLLBACK");
        return false;
    }
    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, out.material_id);
    sqlite3_bind_int (stmt, 3, out.mode_id);
    sqlite3_bind_int (stmt, 4, out.cooling_id);
    if (out.thickness > 0.0)
        sqlite3_bind_double(stmt, 5, out.thickness);
    else
        sqlite3_bind_null(stmt, 5);
    sqlite3_bind_text(stmt, 6, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (!ok) { db_.exec("ROLLBACK"); return false; }

    out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));

    if (!replaceSteps(out.id, out.steps)) {
        db_.exec("ROLLBACK");
        return false;
    }
    if (!db_.exec("COMMIT")) return false;
    return true;
}

bool PartRepository::update(const Part& p) {
    if (!db_.exec("BEGIN")) return false;

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE parts SET name=?, material_id=?, mode_id=?, cooling_id=?, "
        "                 thickness=?, notes=?, updated_at=datetime('now') "
        "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        db_.exec("ROLLBACK");
        return false;
    }
    sqlite3_bind_text(stmt, 1, p.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, p.material_id);
    sqlite3_bind_int (stmt, 3, p.mode_id);
    sqlite3_bind_int (stmt, 4, p.cooling_id);
    if (p.thickness > 0.0)
        sqlite3_bind_double(stmt, 5, p.thickness);
    else
        sqlite3_bind_null(stmt, 5);
    sqlite3_bind_text(stmt, 6, p.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 7, p.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (!ok) { db_.exec("ROLLBACK"); return false; }

    if (!replaceSteps(p.id, p.steps)) {
        db_.exec("ROLLBACK");
        return false;
    }
    if (!db_.exec("COMMIT")) return false;
    return true;
}

bool PartRepository::hide(int id, bool hidden) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE parts SET hidden=?, updated_at=datetime('now') WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, hidden ? 1 : 0);
    sqlite3_bind_int(stmt, 2, id);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        last_error_ = sqlite3_errmsg(db_.handle());
        sqlite3_finalize(stmt);
        return false;
    }
    sqlite3_finalize(stmt);
    return true;
}

bool PartRepository::remove(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "DELETE FROM parts WHERE id=?";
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
