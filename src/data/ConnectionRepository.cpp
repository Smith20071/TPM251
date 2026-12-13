#include "data/ConnectionRepository.h"

namespace {

void fillConnection(sqlite3_stmt* stmt, Connection& c) {
    c.id = sqlite3_column_int(stmt, 0);

    const unsigned char* n = sqlite3_column_text(stmt, 1);
    c.name = n ? reinterpret_cast<const char*>(n) : "";

    c.kind = sqlite3_column_int(stmt, 2);

    const unsigned char* h = sqlite3_column_text(stmt, 3);
    c.host = h ? reinterpret_cast<const char*>(h) : "";
    c.port = sqlite3_column_int(stmt, 4);

    const unsigned char* cp = sqlite3_column_text(stmt, 5);
    c.com_port = cp ? reinterpret_cast<const char*>(cp) : "";

    c.baud        = sqlite3_column_int(stmt, 6);
    c.data_bits   = sqlite3_column_int(stmt, 7);
    c.parity      = sqlite3_column_int(stmt, 8);
    c.stop_bits   = sqlite3_column_int(stmt, 9);
    c.timeout_ms  = sqlite3_column_int(stmt, 10);
    c.enable      = sqlite3_column_int(stmt, 11) != 0;
    c.sort_order  = sqlite3_column_int(stmt, 12);

    const unsigned char* nt = sqlite3_column_text(stmt, 13);
    c.notes = nt ? reinterpret_cast<const char*>(nt) : "";
}

const char* kSelectCols =
    "SELECT id, name, kind, host, port, com_port, baud, data_bits, parity, "
    "       stop_bits, timeout_ms, enable, sort_order, notes "
    "FROM connections ";

} // namespace

bool ConnectionRepository::listAll(std::vector<Connection>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "ORDER BY sort_order, id";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Connection c;
        fillConnection(stmt, c);
        out.push_back(c);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool ConnectionRepository::listEnabled(std::vector<Connection>& out) {
    out.clear();
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE enable = 1 ORDER BY sort_order, id";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Connection c;
        fillConnection(stmt, c);
        out.push_back(c);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool ConnectionRepository::getById(int id, Connection& out) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string(kSelectCols) + "WHERE id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);

    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fillConnection(stmt, out);
        found = true;
    }
    sqlite3_finalize(stmt);
    if (!found) last_error_ = "канал не найден";
    return found;
}

bool ConnectionRepository::countDevices(int id, int& out) {
    out = 0;
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "SELECT COUNT(*) FROM devices WHERE connection_id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);
    if (sqlite3_step(stmt) == SQLITE_ROW) out = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return true;
}

bool ConnectionRepository::insert(Connection& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "INSERT INTO connections (name, kind, host, port, com_port, baud, data_bits, "
        "                         parity, stop_bits, timeout_ms, enable, sort_order, notes) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_text(stmt, 1, out.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, out.kind);
    sqlite3_bind_text(stmt, 3, out.host.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 4, out.port);
    sqlite3_bind_text(stmt, 5, out.com_port.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 6, out.baud);
    sqlite3_bind_int (stmt, 7, out.data_bits);
    sqlite3_bind_int (stmt, 8, out.parity);
    sqlite3_bind_int (stmt, 9, out.stop_bits);
    sqlite3_bind_int (stmt, 10, out.timeout_ms);
    sqlite3_bind_int (stmt, 11, out.enable ? 1 : 0);
    sqlite3_bind_int (stmt, 12, out.sort_order);
    sqlite3_bind_text(stmt, 13, out.notes.c_str(), -1, SQLITE_TRANSIENT);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    if (ok) out.id = static_cast<int>(sqlite3_last_insert_rowid(db_.handle()));
    return ok;
}

bool ConnectionRepository::update(const Connection& c) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE connections SET name=?, kind=?, host=?, port=?, com_port=?, baud=?, "
        "       data_bits=?, parity=?, stop_bits=?, timeout_ms=?, enable=?, "
        "       sort_order=?, notes=? WHERE id=?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_text(stmt, 1, c.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 2, c.kind);
    sqlite3_bind_text(stmt, 3, c.host.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 4, c.port);
    sqlite3_bind_text(stmt, 5, c.com_port.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 6, c.baud);
    sqlite3_bind_int (stmt, 7, c.data_bits);
    sqlite3_bind_int (stmt, 8, c.parity);
    sqlite3_bind_int (stmt, 9, c.stop_bits);
    sqlite3_bind_int (stmt, 10, c.timeout_ms);
    sqlite3_bind_int (stmt, 11, c.enable ? 1 : 0);
    sqlite3_bind_int (stmt, 12, c.sort_order);
    sqlite3_bind_text(stmt, 13, c.notes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 14, c.id);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

bool ConnectionRepository::remove(int id) {
    int used = 0;
    if (!countDevices(id, used)) return false;
    if (used > 0) {
        last_error_ = "к каналу привязаны печи: сначала переназначьте их на другой канал";
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    const char* sql = "DELETE FROM connections WHERE id = ?";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}
