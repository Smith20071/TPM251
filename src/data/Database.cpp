#include "data/Database.h"
#include "utils/Sha256.h"

// ============================================================
//  Встроенная схема (зеркало docs/schema.sql)
//  Версия 2.2 — справочные шаблоны с формулами времени
// ============================================================
static const char* SCHEMA_SQL = R"SQL(
PRAGMA foreign_keys = ON;

CREATE TABLE users (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,
    password   TEXT    NOT NULL,
    is_admin   INTEGER NOT NULL DEFAULT 0 CHECK(is_admin IN (0,1)),
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ============================================================
--  Справочник марок стали
--  gost, group_name — заполняются из CSV или вручную
-- ============================================================
CREATE TABLE materials (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,
    gost       TEXT,
    group_name TEXT,
    sort_order INTEGER NOT NULL DEFAULT 0,
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE modes (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,
    sort_order INTEGER NOT NULL DEFAULT 0,
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE cooling (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,
    sort_order INTEGER NOT NULL DEFAULT 0,
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE parts (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER NOT NULL REFERENCES modes(id),
    cooling_id  INTEGER NOT NULL REFERENCES cooling(id),
    thickness   REAL,
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    updated_at  TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- Шаги рецепта: фиксированные времена (рецепт готов к запуску)
CREATE TABLE steps (
    id       INTEGER PRIMARY KEY AUTOINCREMENT,
    part_id  INTEGER NOT NULL REFERENCES parts(id) ON DELETE CASCADE,
    number   INTEGER NOT NULL CHECK(number BETWEEN 1 AND 5),
    temp     INTEGER NOT NULL,
    rate_min INTEGER NOT NULL DEFAULT 0,
    hold_min INTEGER NOT NULL DEFAULT 0,
    UNIQUE(part_id, number)
);

-- ============================================================
--  Шаблоны (справочные режимы)
--  Уникальность по имени (а не по тройке).
--  notes — большой текст из справочника.
-- ============================================================
CREATE TABLE defaults (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL UNIQUE,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER NOT NULL REFERENCES modes(id),
    cooling_id  INTEGER NOT NULL REFERENCES cooling(id),
    hidden      INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ============================================================
--  Шаги шаблона с формулами времени
--  time = max(min, coeff * thickness)
--  Пустые min и coeff (оба 0) = шаг с фиксированной температурой
--  без времени (используются 0).
-- ============================================================
CREATE TABLE default_steps (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    default_id INTEGER NOT NULL REFERENCES defaults(id) ON DELETE CASCADE,
    number     INTEGER NOT NULL CHECK(number BETWEEN 1 AND 5),
    temp       INTEGER NOT NULL,
    min_rate   INTEGER NOT NULL DEFAULT 0,
    coeff_rate REAL    NOT NULL DEFAULT 0,
    min_hold   INTEGER NOT NULL DEFAULT 0,
    coeff_hold REAL    NOT NULL DEFAULT 0,
    UNIQUE(default_id, number)
);

CREATE TABLE devices (
    id           INTEGER PRIMARY KEY CHECK(id BETWEEN 1 AND 8),
    name         TEXT    NOT NULL DEFAULT '',
    host         TEXT    NOT NULL DEFAULT '',
    port         INTEGER NOT NULL DEFAULT 502,
    addr         INTEGER NOT NULL DEFAULT 16,
    enable       INTEGER NOT NULL DEFAULT 0 CHECK(enable IN (0,1)),
    sort_order   INTEGER NOT NULL DEFAULT 0,
    notes        TEXT,
    last_part_id INTEGER REFERENCES parts(id),
    updated_at   TEXT    NOT NULL DEFAULT (datetime('now'))
);

INSERT INTO devices (id, name, sort_order, enable) VALUES (1, 'Печь 1', 1, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (2, 'Печь 2', 2, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (3, 'Печь 3', 3, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (4, 'Печь 4', 4, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (5, 'Печь 5', 5, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (6, 'Печь 6', 6, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (7, 'Печь 7', 7, 0);
INSERT INTO devices (id, name, sort_order, enable) VALUES (8, 'Печь 8', 8, 0);

CREATE TABLE app_settings (
    id                INTEGER PRIMARY KEY CHECK(id = 1),
    poll_interval_sec INTEGER NOT NULL DEFAULT 5,
    confirm_start     INTEGER NOT NULL DEFAULT 1,
    last_user_name    TEXT    NOT NULL DEFAULT '',
    last_layout       INTEGER NOT NULL DEFAULT 4 CHECK(last_layout IN (1,2,4,8)),
    last_device_id    INTEGER,
    telemetry_scale   INTEGER NOT NULL DEFAULT 10,
    window_x          INTEGER NOT NULL DEFAULT -1,
    window_y          INTEGER NOT NULL DEFAULT -1,
    window_width      INTEGER NOT NULL DEFAULT 900,
    window_height     INTEGER NOT NULL DEFAULT 650
);

INSERT INTO app_settings (id) VALUES (1);

CREATE TABLE log (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now','localtime')),
    event      TEXT    NOT NULL,
    details    TEXT,
    operator   INTEGER REFERENCES users(id),
    device_id  INTEGER REFERENCES devices(id)
);

CREATE TABLE telemetry (
    id         INTEGER PRIMARY KEY,
    device_id  INTEGER NOT NULL REFERENCES devices(id),
    created_at TEXT    NOT NULL,
    temp       REAL    NOT NULL,
    setpoint   REAL,
    output     INTEGER
);

CREATE INDEX idx_parts_material    ON parts(material_id);
CREATE INDEX idx_parts_mode        ON parts(mode_id);
CREATE INDEX idx_steps_part        ON steps(part_id);
CREATE INDEX idx_defaults_lookup   ON defaults(material_id, mode_id);
CREATE INDEX idx_defaults_name     ON defaults(name);
CREATE INDEX idx_default_steps_d   ON default_steps(default_id);
CREATE INDEX idx_devices_sort      ON devices(sort_order, id);
CREATE INDEX idx_log_created       ON log(created_at);
CREATE INDEX idx_log_operator      ON log(operator);
CREATE INDEX idx_log_device        ON log(device_id);
CREATE INDEX idx_telemetry_dev_time ON telemetry(device_id, created_at);
)SQL";


Database::Database() {}
Database::~Database() { close(); }

bool Database::open(const std::string& path) {
    close();
    int rc = sqlite3_open(path.c_str(), &db_);
    if (rc != SQLITE_OK) {
        last_error_ = db_ ? sqlite3_errmsg(db_) : "cannot allocate database handle";
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    }
    char* err = nullptr;
    sqlite3_exec(db_, "PRAGMA foreign_keys = ON", nullptr, nullptr, &err);
    if (err) sqlite3_free(err);
    return true;
}

void Database::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Database::exec(const std::string& sql) {
    if (!db_) { last_error_ = "database is not open"; return false; }
    char* err = nullptr;
    int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        last_error_ = err ? err : "unknown error";
        if (err) sqlite3_free(err);
        return false;
    }
    return true;
}

// ============================================================
//  Миграции: добавить колонки, которых может не быть в старых БД
// ============================================================
namespace {

bool columnExists(sqlite3* db, const char* table, const char* column) {
    std::string sql = std::string("PRAGMA table_info(") + table + ")";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    bool found = false;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* name = sqlite3_column_text(stmt, 1);
        if (name && std::string(reinterpret_cast<const char*>(name)) == column) {
            found = true;
            break;
        }
    }
    sqlite3_finalize(stmt);
    return found;
}

} // namespace

bool Database::initSchema() {
    if (!db_) { last_error_ = "database is not open"; return false; }

    // 1. Есть ли уже таблица users?
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_,
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='users'",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) { last_error_ = sqlite3_errmsg(db_); return false; }
    bool exists = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) exists = sqlite3_column_int(stmt, 0) > 0;
    sqlite3_finalize(stmt);

    // 2. Если нет — создаём схему целиком
    if (!exists) {
        if (!exec(SCHEMA_SQL)) return false;
    }

    // 3. Миграции: колонки, появившиеся в новых версиях
    if (!columnExists(db_, "materials", "gost")) {
        if (!exec("ALTER TABLE materials ADD COLUMN gost TEXT")) return false;
    }
    if (!columnExists(db_, "materials", "group_name")) {
        if (!exec("ALTER TABLE materials ADD COLUMN group_name TEXT")) return false;
    }
    if (!columnExists(db_, "devices", "last_part_id")) {
        if (!exec("ALTER TABLE devices ADD COLUMN last_part_id INTEGER REFERENCES parts(id)"))
            return false;
    }

    if (!columnExists(db_, "app_settings", "telemetry_scale")) {
        if (!exec("ALTER TABLE app_settings ADD COLUMN telemetry_scale INTEGER NOT NULL DEFAULT 10"))
            return false;
    }

    // 4. Если нет ни одного пользователя — создаём admin/admin
    stmt = nullptr;
    rc = sqlite3_prepare_v2(db_, "SELECT count(*) FROM users", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) { last_error_ = sqlite3_errmsg(db_); return false; }
    int userCount = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) userCount = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);

    if (userCount == 0) {
        std::string adminHash = sha256::hash("admin");
        std::string sql = "INSERT INTO users (name, password, is_admin) VALUES ('admin', '"
                        + adminHash + "', 1)";
        if (!exec(sql)) return false;
    }

    return true;
}

// ============================================================
//  Совместимость: старые аксессоры
// ============================================================
std::string Database::getSettingText(const std::string& key, const std::string& def) {
    if (!db_) return def;
    std::string sql = "SELECT " + key + " FROM app_settings WHERE id = 1";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
        return def;
    std::string result = def;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* t = sqlite3_column_text(stmt, 0);
        if (t) result = reinterpret_cast<const char*>(t);
    }
    sqlite3_finalize(stmt);
    return result;
}

bool Database::setSettingText(const std::string& key, const std::string& value) {
    if (!db_) return false;
    std::string sql = "UPDATE app_settings SET " + key + " = ? WHERE id = 1";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_);
        return false;
    }
    sqlite3_bind_text(stmt, 1, value.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_);
    sqlite3_finalize(stmt);
    return ok;
}