#include "data/CurveRepository.h"

#include <algorithm>

namespace {

void fillCurve(sqlite3_stmt* stmt, CurvePoint& c) {
    c.id          = sqlite3_column_int(stmt, 0);
    c.material_id = sqlite3_column_int(stmt, 1);
    c.mode_id     = sqlite3_column_int(stmt, 2);
    c.temp        = sqlite3_column_int(stmt, 3);
    c.hardness    = sqlite3_column_double(stmt, 4);
    c.hard_min    = sqlite3_column_int(stmt, 5);
    c.hard_max    = sqlite3_column_int(stmt, 6);
    c.hold_h      = sqlite3_column_double(stmt, 7);
    c.section_mm  = sqlite3_column_int(stmt, 8);
    c.src         = sqlite3_column_int(stmt, 9);

    const unsigned char* q = sqlite3_column_text(stmt, 10);
    c.quench = q ? reinterpret_cast<const char*>(q) : "";
    const unsigned char* sn = sqlite3_column_text(stmt, 11);
    c.src_name = sn ? reinterpret_cast<const char*>(sn) : "";
    const unsigned char* st = sqlite3_column_text(stmt, 12);
    c.status = st ? reinterpret_cast<const char*>(st) : "";
    const unsigned char* n = sqlite3_column_text(stmt, 13);
    c.notes = n ? reinterpret_cast<const char*>(n) : "";
}

const char* kSelectCols =
    "SELECT id, material_id, mode_id, temp, hardness, hard_min, hard_max, "
    "       hold_h, section_mm, src, quench, src_name, status, notes "
    "FROM curves ";

} // namespace

bool CurveRepository::listByMaterial(int materialId, std::vector<CurvePoint>& out) {
    return listByMaterialMode(materialId, 0, out);
}

bool CurveRepository::listByMaterialMode(int materialId, int modeId,
                                         std::vector<CurvePoint>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;

    std::string sql = std::string(kSelectCols) + "WHERE material_id = ? ";
    if (modeId > 0) sql += "AND mode_id = ? ";
    sql += "ORDER BY temp";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);
    if (modeId > 0) sqlite3_bind_int(stmt, 2, modeId);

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

bool CurveRepository::tempForHardness(const std::vector<CurvePoint>& points,
                                      double targetHrc, int& outTemp) {
    outTemp = 0;
    if (points.size() < 2) return false;

    // Точки идут по возрастанию температуры; твёрдость при этом падает.
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        const double h1 = points[i].hardness;
        const double h2 = points[i + 1].hardness;
        if (h1 == h2) continue;

        const double lo = std::min(h1, h2);
        const double hi = std::max(h1, h2);
        if (targetHrc < lo || targetHrc > hi) continue;

        const double k = (h1 - targetHrc) / (h1 - h2);
        const double t = points[i].temp + k * (points[i + 1].temp - points[i].temp);
        outTemp = static_cast<int>(t + 0.5);
        return true;
    }
    return false;
}

bool CurveRepository::insert(CurvePoint& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO curves (material_id, mode_id, temp, hardness, hard_min, hard_max, "
        "                    hold_h, section_mm, quench, src, src_name, status, notes) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, out.material_id);
    if (out.mode_id > 0) sqlite3_bind_int(stmt, 2, out.mode_id);
    else                 sqlite3_bind_null(stmt, 2);
    sqlite3_bind_int(stmt, 3, out.temp);
    sqlite3_bind_double(stmt, 4, out.hardness);
    sqlite3_bind_int(stmt, 5, out.hard_min);
    sqlite3_bind_int(stmt, 6, out.hard_max);
    sqlite3_bind_double(stmt, 7, out.hold_h);
    sqlite3_bind_int(stmt, 8, out.section_mm);
    sqlite3_bind_text(stmt, 9, out.quench.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 10, out.src);
    sqlite3_bind_text(stmt, 11, out.src_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 12, out.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 13, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool CurveRepository::update(const CurvePoint& p) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE curves SET material_id=?, mode_id=?, temp=?, hardness=?, hard_min=?, "
        "                  hard_max=?, hold_h=?, section_mm=?, quench=?, src=?, "
        "                  src_name=?, status=?, notes=? WHERE id=?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int(stmt, 1, p.material_id);
    if (p.mode_id > 0) sqlite3_bind_int(stmt, 2, p.mode_id);
    else               sqlite3_bind_null(stmt, 2);
    sqlite3_bind_int(stmt, 3, p.temp);
    sqlite3_bind_double(stmt, 4, p.hardness);
    sqlite3_bind_int(stmt, 5, p.hard_min);
    sqlite3_bind_int(stmt, 6, p.hard_max);
    sqlite3_bind_double(stmt, 7, p.hold_h);
    sqlite3_bind_int(stmt, 8, p.section_mm);
    sqlite3_bind_text(stmt, 9, p.quench.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 10, p.src);
    sqlite3_bind_text(stmt, 11, p.src_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 12, p.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 13, p.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 14, p.id);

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
