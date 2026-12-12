#include "data/CurveRepository.h"

namespace {

void fillCurve(sqlite3_stmt* stmt, CurvePoint& c) {
    c.id = sqlite3_column_int(stmt, 0);
    c.material_id = sqlite3_column_int(stmt, 1);
    c.temp = sqlite3_column_int(stmt, 2);
    c.hardness = sqlite3_column_double(stmt, 3);
    c.src = sqlite3_column_int(stmt, 4);

    const unsigned char* sn = sqlite3_column_text(stmt, 5);
    c.src_name = sn ? reinterpret_cast<const char*>(sn) : "";

    const unsigned char* n = sqlite3_column_text(stmt, 6);
    c.notes = n ? reinterpret_cast<const char*>(n) : "";
}

const char* kSelectCols =
    "SELECT id, material_id, temp, hardness, src, src_name, notes "
    "FROM curves ";

} // namespace

bool CurveRepository::listByMaterial(int materialId, std::vector<CurvePoint>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) +
                      "WHERE material_id = ? ORDER BY temp";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        CurvePoint c;
        fillCurve(stmt, c);
        out.push_back(c);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool CurveRepository::listAll(std::vector<CurvePoint>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY material_id, temp";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        CurvePoint c;
        fillCurve(stmt, c);
        out.push_back(c);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool CurveRepository::insert(CurvePoint& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO curves (material_id, temp, hardness, src, src_name, notes) "
        "VALUES (?, ?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, out.material_id);
    sqlite3_bind_int(stmt, 2, out.temp);
    sqlite3_bind_double(stmt, 3, out.hardness);
    sqlite3_bind_int(stmt, 4, out.src);
    sqlite3_bind_text(stmt, 5, out.src_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool CurveRepository::update(const CurvePoint& p) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE curves SET material_id=?, temp=?, hardness=?, src=?, "
        "                  src_name=?, notes=? WHERE id=?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, p.material_id);
    sqlite3_bind_int(stmt, 2, p.temp);
    sqlite3_bind_double(stmt, 3, p.hardness);
    sqlite3_bind_int(stmt, 4, p.src);
    sqlite3_bind_text(stmt, 5, p.src_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, p.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 7, p.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool CurveRepository::remove(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "DELETE FROM curves WHERE id = ?";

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

bool CurveRepository::countByMaterial(int materialId, int& out) {
    out = 0;
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "SELECT COUNT(*) FROM curves WHERE material_id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return true;
}