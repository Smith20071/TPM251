#include "data/DefaultRepository.h"

namespace {

void fillDefault(sqlite3_stmt* stmt, Default& d) {
    d.id          = sqlite3_column_int(stmt, 0);

    const unsigned char* n = sqlite3_column_text(stmt, 1);
    d.name        = n ? reinterpret_cast<const char*>(n) : "";

    d.material_id = sqlite3_column_int(stmt, 2);
    d.mode_id     = sqlite3_column_int(stmt, 3);
    d.cooling_id  = sqlite3_column_int(stmt, 4);
    d.hidden      = sqlite3_column_int(stmt, 5) != 0;

    const unsigned char* nt = sqlite3_column_text(stmt, 6);
    d.notes       = nt ? reinterpret_cast<const char*>(nt) : "";

    const unsigned char* c = sqlite3_column_text(stmt, 7);
    d.created_at  = c ? reinterpret_cast<const char*>(c) : "";

    const unsigned char* mn = sqlite3_column_text(stmt, 8);
    d.material_name = mn ? reinterpret_cast<const char*>(mn) : "";

    const unsigned char* md = sqlite3_column_text(stmt, 9);
    d.mode_name     = md ? reinterpret_cast<const char*>(md) : "";

    const unsigned char* cl = sqlite3_column_text(stmt, 10);
    d.cooling_name  = cl ? reinterpret_cast<const char*>(cl) : "";

    const unsigned char* g = sqlite3_column_text(stmt, 11);
    d.material_gost = g ? reinterpret_cast<const char*>(g) : "";

    const unsigned char* gr = sqlite3_column_text(stmt, 12);
    d.material_group = gr ? reinterpret_cast<const char*>(gr) : "";
}

const char* kSelectWithJoins =
    "SELECT d.id, d.name, d.material_id, d.mode_id, d.cooling_id, "
    "       d.hidden, d.notes, d.created_at, "
    "       m.name, mo.name, c.name, m.gost, m.group_name "
    "FROM defaults d "
    "LEFT JOIN materials m  ON d.material_id = m.id "
    "LEFT JOIN modes     mo ON d.mode_id     = mo.id "
    "LEFT JOIN cooling   c  ON d.cooling_id  = c.id ";

} // namespace

// ============================================================
//  Чтение шагов
// ============================================================
bool DefaultRepository::loadSteps(int default_id, std::vector<DefaultStep>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT id, number, temp, min_rate, coeff_rate, min_hold, coeff_hold "
        "FROM default_steps WHERE default_id=? ORDER BY number";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, default_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        DefaultStep s;
        s.id         = sqlite3_column_int(stmt, 0);
        s.number     = sqlite3_column_int(stmt, 1);
        s.temp       = sqlite3_column_int(stmt, 2);
        s.min_rate   = sqlite3_column_int(stmt, 3);
        s.coeff_rate = sqlite3_column_double(stmt, 4);
        s.min_hold   = sqlite3_column_int(stmt, 5);
        s.coeff_hold = sqlite3_column_double(stmt, 6);
        out.push_back(s);
    }
    sqlite3_finalize(stmt);
    return true;
}

// ============================================================
//  Запись шагов (удалить все, вставить новые)
// ============================================================
bool DefaultRepository::replaceSteps(int default_id,
                                     const std::vector<DefaultStep>& steps) {
    // Удаляем старые
    {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_.handle(),
                "DELETE FROM default_steps WHERE default_id=?",
                -1, &stmt, nullptr) != SQLITE_OK) {
            last_error_ = sqlite3_errmsg(db_.handle());
            return false;
        }
        sqlite3_bind_int(stmt, 1, default_id);
        bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
        if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
        sqlite3_finalize(stmt);
        if (!ok) return false;
    }

    // Вставляем новые
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO default_steps "
        "(default_id, number, temp, min_rate, coeff_rate, min_hold, coeff_hold) "
        "VALUES (?, ?, ?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    for (const auto& s : steps) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        sqlite3_bind_int   (stmt, 1, default_id);
        sqlite3_bind_int   (stmt, 2, s.number);
        sqlite3_bind_int   (stmt, 3, s.temp);
        sqlite3_bind_int   (stmt, 4, s.min_rate);
        sqlite3_bind_double(stmt, 5, s.coeff_rate);
        sqlite3_bind_int   (stmt, 6, s.min_hold);
        sqlite3_bind_double(stmt, 7, s.coeff_hold);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            last_error_ = sqlite3_errmsg(db_.handle());
            sqlite3_finalize(stmt);
            return false;
        }
    }
    sqlite3_finalize(stmt);
    return true;
}

// ============================================================
//  Список всех шаблонов (с именами, ГОСТ, группой)
// ============================================================
bool DefaultRepository::listAll(std::vector<Default>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "ORDER BY d.name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Default d;
        fillDefault(stmt, d);
        out.push_back(std::move(d));
    }
    sqlite3_finalize(stmt);

    for (auto& d : out) {
        if (!loadSteps(d.id, d.steps)) return false;
    }
    return true;
}

// ============================================================
//  Один шаблон по id
// ============================================================
bool DefaultRepository::getById(int id, Default& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "WHERE d.id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillDefault(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    if (!found) return false;
    return loadSteps(out.id, out.steps);
}

// ============================================================
//  Поиск по имени (для проверки дублей при импорте)
// ============================================================
bool DefaultRepository::findByName(const std::string& name, Default& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins) + "WHERE d.name=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillDefault(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    if (!found) return false;
    return loadSteps(out.id, out.steps);
}

bool DefaultRepository::existsByName(const std::string& name) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "SELECT 1 FROM defaults WHERE name=? LIMIT 1";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    bool found = (sqlite3_step(stmt) == SQLITE_ROW);
    sqlite3_finalize(stmt);
    return found;
}

// ============================================================
//  Список шаблонов по паре (материал, режим) — для PartDialog
// ============================================================
bool DefaultRepository::listByMaterialAndMode(int materialId, int modeId,
                                              std::vector<Default>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectWithJoins)
        + "WHERE d.material_id=? AND d.mode_id=? AND d.hidden=0 "
          "ORDER BY d.name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, materialId);
    sqlite3_bind_int(stmt, 2, modeId);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Default d;
        fillDefault(stmt, d);
        out.push_back(std::move(d));
    }
    sqlite3_finalize(stmt);

    for (auto& d : out) {
        if (!loadSteps(d.id, d.steps)) return false;
    }
    return true;
}

// ============================================================
//  Вставка шаблона + шаги
// ============================================================
bool DefaultRepository::insert(Default& out) {
    if (!db_.exec("BEGIN")) return false;

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO defaults "
        "(name, material_id, mode_id, cooling_id, hidden, notes) "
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
    sqlite3_bind_int (stmt, 5, out.hidden ? 1 : 0);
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

// ============================================================
//  Обновление шаблона (шаги пересоздаются)
// ============================================================
bool DefaultRepository::update(const Default& d) {
    if (!db_.exec("BEGIN")) return false;

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE defaults SET "
        "  name=?, material_id=?, mode_id=?, cooling_id=?, "
        "  hidden=?, notes=? "
        "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        db_.exec("ROLLBACK");
        return false;
    }
    sqlite3_bind_text(stmt, 1, d.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, d.material_id);
    sqlite3_bind_int (stmt, 3, d.mode_id);
    sqlite3_bind_int (stmt, 4, d.cooling_id);
    sqlite3_bind_int (stmt, 5, d.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 6, d.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 7, d.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (!ok) { db_.exec("ROLLBACK"); return false; }

    if (!replaceSteps(d.id, d.steps)) {
        db_.exec("ROLLBACK");
        return false;
    }
    if (!db_.exec("COMMIT")) return false;
    return true;
}

// ============================================================
//  Скрыть
// ============================================================
bool DefaultRepository::hide(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE defaults SET hidden=1 WHERE id=?";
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