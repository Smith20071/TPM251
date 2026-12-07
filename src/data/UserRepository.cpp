#include "data/UserRepository.h"
#include "utils/Sha256.h"

namespace {

void fillUser(sqlite3_stmt* stmt, User& u) {
    u.id         = sqlite3_column_int(stmt, 0);
    const unsigned char* n = sqlite3_column_text(stmt, 1);
    u.name       = n ? reinterpret_cast<const char*>(n) : "";
    const unsigned char* p = sqlite3_column_text(stmt, 2);
    u.password   = p ? reinterpret_cast<const char*>(p) : "";
    u.is_admin   = sqlite3_column_int(stmt, 3) != 0;
    u.hidden     = sqlite3_column_int(stmt, 4) != 0;
    const unsigned char* nt = sqlite3_column_text(stmt, 5);
    u.notes      = nt ? reinterpret_cast<const char*>(nt) : "";
    const unsigned char* c = sqlite3_column_text(stmt, 6);
    u.created_at = c ? reinterpret_cast<const char*>(c) : "";
}

const char* kSelectCols =
    "SELECT id, name, password, is_admin, hidden, notes, created_at FROM users ";

} // namespace

bool UserRepository::findByName(const std::string& name, User& out) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_.handle(),
            "SELECT id, name, password, is_admin, hidden, notes, created_at "
            "FROM users WHERE name=? AND hidden=0",
            -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillUser(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool UserRepository::authenticate(const std::string& name,
                                  const std::string& password, User& out) {
    if (!findByName(name, out)) return false;
    return out.password == sha256::hash(password);
}

bool UserRepository::listAll(std::vector<User>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY name";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        User u;
        fillUser(stmt, u);
        out.push_back(u);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool UserRepository::getById(int id, User& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillUser(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool UserRepository::insert(User& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO users (name, password, is_admin, hidden, notes) "
        "VALUES (?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    // out.password содержит открытый текст — хешируем перед записью
    std::string hash = sha256::hash(out.password);

    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, hash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 3, out.is_admin ? 1 : 0);
    sqlite3_bind_int (stmt, 4, out.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 5, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) {
        out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
        out.password = hash;   // заменяем открытый пароль хешем
    }
    return ok;
}

bool UserRepository::update(const User& u) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE users SET name=?, is_admin=?, hidden=?, notes=? WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_text(stmt, 1, u.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, u.is_admin ? 1 : 0);
    sqlite3_bind_int (stmt, 3, u.hidden ? 1 : 0);
    sqlite3_bind_text(stmt, 4, u.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 5, u.id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool UserRepository::setPassword(int id, const std::string& plainPassword) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE users SET password=? WHERE id=?";
    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    std::string hash = sha256::hash(plainPassword);
    sqlite3_bind_text(stmt, 1, hash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, id);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool UserRepository::hide(int id) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "UPDATE users SET hidden=1 WHERE id=?";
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