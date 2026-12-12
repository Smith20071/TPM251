#include "data/ExclusionRepository.h"

namespace {

void fillExclusion(sqlite3_stmt* stmt, Exclusion& e) {
    e.id          = sqlite3_column_int(stmt, 0);
    e.material_id = sqlite3_column_int(stmt, 1);
    e.mode_id     = sqlite3_column_int(stmt, 2);
    e.temp_from   = sqlite3_column_int(stmt, 3);
    e.temp_to     = sqlite3_column_int(stmt, 4);

    const unsigned char* w = sqlite3_column_text(stmt, 5);
    e.warning = w ? reinterpret_cast<const char*>(w) : "";
}

const char* kSelectCols =
    "SELECT id, material_id, mode_id, temp_from, temp_to, warning "
    "FROM exclusions ";

} // namespace

bool ExclusionRepository::listAll(std::vector<Exclusion>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) +
                      "ORDER BY material_id, mode_id, temp_from";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Exclusion e;
        fillExclusion(stmt, e);
        out.push_back(e);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool ExclusionRepository::listByMaterialAndMode(int materialId, int modeId,
                                                std::vector<Exclusion>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) +
                      "WHERE material_id = ? AND mode_id = ? ORDER BY temp_from";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);
    sqlite3_bind_int(stmt, 2, modeId);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Exclusion e;
        fillExclusion(stmt, e);
        out.push_back(e);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool ExclusionRepository::insert(Exclusion& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO exclusions (material_id, mode_id, temp_from, temp_to, warning) "
        "VALUES (?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, out.material_id);
    sqlite3_bind_int(stmt, 2, out.mode_id);
    sqlite3_bind_int(stmt, 3, out.temp_from);
    sqlite3_bind_int(stmt, 4, out.temp_to);
    sqlite3_bind_text(stmt, 5, out.warning.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool ExclusionRepository::update(const Exclusion& e) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE exclusions SET material_id=?, mode_id=?, temp_from=?, "
        "                     temp_to=?, warning=? WHERE id=?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, e.material_id);
    sqlite3_bind_int(stmt, 2, e.mode_id);
    sqlite3_bind_int(stmt, 3, e.temp_from);
    sqlite3_bind_int(stmt, 4, e.temp_to);
    sqlite3_bind_text(stmt, 5, e.warning.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 6, e.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool ExclusionRepository::remove(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "DELETE FROM exclusions WHERE id = ?";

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