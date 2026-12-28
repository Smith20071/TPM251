#include "data/Database.h"
#include "utils/Sha256.h"
#include "utils/Logger.h"
#include <wx/string.h>
#include <cstdio>
#include <ctime>
#include <utility>
#include <vector>

// ============================================================
//  Встроенная схема базы (единственный источник истины: docs/schema.sql
//  был рудиментом раннего этапа и удалён)
//  Версия 2.5 - карты маршрутов (скелет + рецепты), extra_tab в modes
// ============================================================
static const char* SCHEMA_SQL = R"SQL(
PRAGMA foreign_keys = ON;

-- Event types
CREATE TABLE event_types (
    id   INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE
);

-- Users
CREATE TABLE users (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,
    password   TEXT    NOT NULL,
    is_admin   INTEGER NOT NULL DEFAULT 0 CHECK(is_admin IN (0,1)),
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- Materials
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

-- Modes (extra_tab: 0 = нет вкладки, 1 = Точки, 2+ = резерв)
CREATE TABLE modes (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,
    sort_order INTEGER NOT NULL DEFAULT 0,
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    extra_tab  INTEGER NOT NULL DEFAULT 0,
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
    hidden      INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    updated_at  TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE steps (
    id       INTEGER PRIMARY KEY AUTOINCREMENT,
    part_id  INTEGER NOT NULL REFERENCES parts(id) ON DELETE CASCADE,
    number   INTEGER NOT NULL CHECK(number BETWEEN 1 AND 5),
    temp     INTEGER NOT NULL,
    rate_min INTEGER NOT NULL DEFAULT 0,
    hold_min INTEGER NOT NULL DEFAULT 0,
    UNIQUE(part_id, number)
);

CREATE TABLE defaults (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL UNIQUE,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER NOT NULL REFERENCES modes(id),
    cooling_id  INTEGER NOT NULL REFERENCES cooling(id),
    hard_min    INTEGER NOT NULL DEFAULT 0,
    hard_max    INTEGER NOT NULL DEFAULT 0,
    hard_sign   TEXT    NOT NULL DEFAULT '',
    hidden      INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now'))
);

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

-- Curves (temper -> hardness)
CREATE TABLE curves (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER NOT NULL DEFAULT 0 REFERENCES modes(id),
    temp        INTEGER NOT NULL,
    hardness    REAL    NOT NULL,
    hard_min    INTEGER NOT NULL DEFAULT 0,
    hard_max    INTEGER NOT NULL DEFAULT 0,
    hold_h      REAL    NOT NULL DEFAULT 0,
    section_mm  INTEGER NOT NULL DEFAULT 0,
    quench      TEXT    NOT NULL DEFAULT '',
    src         INTEGER NOT NULL DEFAULT 0,
    src_name    TEXT    NOT NULL DEFAULT '',
    status      TEXT    NOT NULL DEFAULT 'active',
    notes       TEXT
);

CREATE INDEX idx_curves_material ON curves(material_id, temp);
CREATE INDEX idx_curves_mode     ON curves(material_id, mode_id, temp);

-- Exclusions (forbidden zones)
CREATE TABLE exclusions (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER REFERENCES modes(id),
    temp_from   INTEGER NOT NULL,
    temp_to     INTEGER NOT NULL,
    kind        TEXT    NOT NULL DEFAULT '',
    warning     TEXT    NOT NULL,
    trust       TEXT    NOT NULL DEFAULT '',
    source      TEXT    NOT NULL DEFAULT ''
);

CREATE INDEX idx_exclusions_material ON exclusions(material_id, mode_id);

-- Default routes (template cards)
CREATE TABLE default_routes (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    hard_min    INTEGER NOT NULL,
    hard_max    INTEGER NOT NULL,
    op1_id      INTEGER NOT NULL REFERENCES defaults(id),
    op2_id      INTEGER REFERENCES defaults(id),
    op3_id      INTEGER REFERENCES defaults(id),
    purpose     TEXT,
    notes       TEXT,
    hidden      INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    UNIQUE(material_id, name)
);

CREATE INDEX idx_default_routes_material ON default_routes(material_id, hard_min, hard_max);

-- Routes (factual cards: skeleton modes + recipes)
CREATE TABLE routes (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL,
    material_id INTEGER NOT NULL REFERENCES materials(id),
    hard_target INTEGER NOT NULL,
    thickness   REAL,
    mode1_id    INTEGER REFERENCES modes(id),
    mode2_id    INTEGER REFERENCES modes(id),
    mode3_id    INTEGER REFERENCES modes(id),
    part1_id    INTEGER REFERENCES parts(id),
    part2_id    INTEGER REFERENCES parts(id),
    part3_id    INTEGER REFERENCES parts(id),
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    updated_at  TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE INDEX idx_routes_material ON routes(material_id);

-- Каналы связи: один COM-порт (RTU) или один TCP-шлюз.
-- На одном канале может быть несколько приборов (devices.addr).
CREATE TABLE connections (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL DEFAULT '',
    kind        INTEGER NOT NULL DEFAULT 0 CHECK(kind IN (0,1)),
    host        TEXT    NOT NULL DEFAULT '',
    port        INTEGER NOT NULL DEFAULT 502,
    com_port    TEXT    NOT NULL DEFAULT 'COM1',
    baud        INTEGER NOT NULL DEFAULT 9600,
    data_bits   INTEGER NOT NULL DEFAULT 8,
    parity      INTEGER NOT NULL DEFAULT 0,
    stop_bits   INTEGER NOT NULL DEFAULT 1,
    timeout_ms  INTEGER NOT NULL DEFAULT 1000,
    enable      INTEGER NOT NULL DEFAULT 1 CHECK(enable IN (0,1)),
    sort_order  INTEGER NOT NULL DEFAULT 0,
    notes       TEXT
);

-- Devices
CREATE TABLE devices (
    id           INTEGER PRIMARY KEY CHECK(id BETWEEN 1 AND 8),
    name         TEXT    NOT NULL DEFAULT '',
    host         TEXT    NOT NULL DEFAULT '',
    port         INTEGER NOT NULL DEFAULT 502,
    addr         INTEGER NOT NULL DEFAULT 16,
    connection_id INTEGER REFERENCES connections(id),
    enable       INTEGER NOT NULL DEFAULT 0 CHECK(enable IN (0,1)),
    max_temp     REAL    NOT NULL DEFAULT 0,
    pid_test_no  INTEGER NOT NULL DEFAULT 0,
    pid_setpoint REAL    NOT NULL DEFAULT 0,
    pid_hys      REAL    NOT NULL DEFAULT 1,
    pid_thp      REAL    NOT NULL DEFAULT 1,
    pid_tl       REAL    NOT NULL DEFAULT 0.05,
    pid_max_time_min INTEGER NOT NULL DEFAULT 240,
    pid_min_cycles   INTEGER NOT NULL DEFAULT 3,
    pid_auto_cycles  INTEGER NOT NULL DEFAULT 1,
    pid_preheat_enabled INTEGER NOT NULL DEFAULT 1,
    pid_preheat_temp REAL NOT NULL DEFAULT 0,
    pid_preheat_ramp_min INTEGER NOT NULL DEFAULT 30,
    pid_preheat_hold_min INTEGER NOT NULL DEFAULT 15,
    pid_last_result  TEXT    NOT NULL DEFAULT '',
    warmup_temp      INTEGER NOT NULL DEFAULT 400,
    warmup_ramp_min  INTEGER NOT NULL DEFAULT 60,
    warmup_hold_min  INTEGER NOT NULL DEFAULT 120,
    warmup_extra_min INTEGER NOT NULL DEFAULT 20,
    warmup_slot      INTEGER NOT NULL DEFAULT 3,
    warmup_ready_min INTEGER NOT NULL DEFAULT 510,
    sort_order   INTEGER NOT NULL DEFAULT 0,
    notes        TEXT,
    last_part_id INTEGER REFERENCES parts(id),
    updated_at   TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- Задание планировщика «Прогрев печи» (одно на печь)
CREATE TABLE warmup_tasks (
    device_id  INTEGER PRIMARY KEY CHECK(device_id BETWEEN 1 AND 8),
    slot       INTEGER NOT NULL CHECK(slot BETWEEN 1 AND 3),
    temp       INTEGER NOT NULL,
    ramp_min   INTEGER NOT NULL,
    hold_min   INTEGER NOT NULL,
    extra_min  INTEGER NOT NULL,
    start_at   INTEGER NOT NULL,
    ready_at   INTEGER NOT NULL,
    started_at INTEGER NOT NULL DEFAULT 0,
    status     TEXT    NOT NULL DEFAULT 'armed',
    message    TEXT    NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL,
    updated_at INTEGER NOT NULL
);

-- App settings
CREATE TABLE app_settings (
    id                 INTEGER PRIMARY KEY CHECK(id = 1),
    poll_interval_sec  INTEGER NOT NULL DEFAULT 5,
    read_attempts      INTEGER NOT NULL DEFAULT 3 CHECK(read_attempts BETWEEN 1 AND 5),
    confirm_start      INTEGER NOT NULL DEFAULT 1,
    last_user_name     TEXT    NOT NULL DEFAULT '',
    last_layout        INTEGER NOT NULL DEFAULT 4 CHECK(last_layout IN (1,2,4,8)),
    last_device_id     INTEGER,
    telemetry_scale    INTEGER NOT NULL DEFAULT 10,
    telemetry_temp_max INTEGER NOT NULL DEFAULT 1300,
    telemetry_show_power INTEGER NOT NULL DEFAULT 1,
    close_action       TEXT    NOT NULL DEFAULT 'tray',
    history_depth_days INTEGER NOT NULL DEFAULT 30,
    sound_enabled      INTEGER NOT NULL DEFAULT 1 CHECK(sound_enabled IN (0,1)),
    sound_duration_sec INTEGER NOT NULL DEFAULT 300,
    sound_volume       INTEGER NOT NULL DEFAULT 70 CHECK(sound_volume BETWEEN 0 AND 100),
    window_x           INTEGER NOT NULL DEFAULT -1,
    window_y           INTEGER NOT NULL DEFAULT -1,
    window_width       INTEGER NOT NULL DEFAULT 900,
    window_height      INTEGER NOT NULL DEFAULT 650,
    update_url         TEXT    NOT NULL DEFAULT '', -- историческое имя: локальная папка обновлений
    update_mode        TEXT    NOT NULL DEFAULT 'start',
    update_last_check  INTEGER NOT NULL DEFAULT 0,
    update_last_run_version TEXT NOT NULL DEFAULT '',
    update_last_run_build   INTEGER NOT NULL DEFAULT 0,
    update_pending_version  TEXT NOT NULL DEFAULT '',
    update_pending_changes  TEXT NOT NULL DEFAULT '',
    installation_id    TEXT    NOT NULL DEFAULT '',
    send_stats         INTEGER NOT NULL DEFAULT 1 CHECK(send_stats IN (0,1)),
    stats_consent_version INTEGER NOT NULL DEFAULT 0,
    stats_last_sent    INTEGER NOT NULL DEFAULT 0
);

INSERT INTO app_settings (id) VALUES (1);

-- Размер и положение окон интерфейса (у каждого окна — своя строка)
CREATE TABLE window_sizes (
    name       TEXT PRIMARY KEY,
    x          INTEGER NOT NULL DEFAULT -1,
    y          INTEGER NOT NULL DEFAULT -1,
    width      INTEGER NOT NULL,
    height     INTEGER NOT NULL,
    updated_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- Log
CREATE TABLE log (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now','localtime')),
    event_id   INTEGER NOT NULL REFERENCES event_types(id),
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
    output     INTEGER,
    target_setpoint REAL,
    pid_test_no INTEGER NOT NULL DEFAULT 0,
    mode       INTEGER,
    program    INTEGER,
    step       INTEGER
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
CREATE INDEX idx_log_device_event_time ON log(device_id, event_id, created_at);
CREATE INDEX idx_telemetry_dev_time ON telemetry(device_id, created_at);
)SQL";


Database::Database() {}
Database::~Database() { close(); }

bool Database::open(const std::string& path) {
    close();
    path_ = path;

    // База пишется и из UI, и из потока канала: при THREADSAFE=0 SQLite
    // не имеет мьютексов и страницы повреждаются (проверено на практике)
    if (sqlite3_threadsafe() == 0) {
        Logger::error("SQLite собран с SQLITE_THREADSAFE=0! "
                      "Возможна порча базы при записи из потоков - пересоберите "
                      "third_party/sqlite с -DSQLITE_THREADSAFE=1");
    }

    int rc = sqlite3_open(path.c_str(), &db_);
    if (rc != SQLITE_OK) {
        last_error_ = db_ ? sqlite3_errmsg(db_) : "cannot allocate database handle";
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    }
    char* err = nullptr;
    sqlite3_exec(db_, "PRAGMA foreign_keys = ON", nullptr, nullptr, &err);
    if (err) sqlite3_free(err);
    // Ждать освобождения базы, а не падать сразу: авария могла оставить журнал,
    // и первому обращению нужно время на откат.
    sqlite3_busy_timeout(db_, 5000);
    return true;
}

namespace {

std::string nowStamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tmv{};
    localtime_s(&tmv, &t);
    char buf[32] = {0};
    std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tmv);
    return std::string(buf);
}

// Проверка, что строка — корректный UTF-8 (в базе всё хранится в UTF-8,
// а строки из exe приходят в CP1251)
bool isValidUtf8(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        size_t n = 0;
        if (c < 0x80) n = 1;
        else if ((c & 0xE0) == 0xC0) n = 2;
        else if ((c & 0xF0) == 0xE0) n = 3;
        else if ((c & 0xF8) == 0xF0) n = 4;
        else return false;
        if (i + n > s.size()) return false;
        for (size_t k = 1; k < n; ++k)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

} // namespace

bool Database::quickCheck(std::string& problems, bool& busy) {
    problems.clear();
    busy = false;
    if (!db_) { problems = "database is not open"; return false; }

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "PRAGMA quick_check", -1, &st, nullptr) != SQLITE_OK) {
        problems = sqlite3_errmsg(db_);
        busy = (sqlite3_errcode(db_) == SQLITE_BUSY ||
                sqlite3_errcode(db_) == SQLITE_LOCKED);
        return false;
    }

    bool ok = true;
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const unsigned char* t = sqlite3_column_text(st, 0);
        const std::string line = t ? reinterpret_cast<const char*>(t) : "";
        if (line != "ok") {
            ok = false;
            if (!problems.empty()) problems += "; ";
            problems += line;
        }
    }
    if (rc != SQLITE_DONE) {
        ok = false;
        busy = (rc == SQLITE_BUSY || rc == SQLITE_LOCKED);
        const char* e = sqlite3_errmsg(db_);
        if (!problems.empty()) problems += "; ";
        problems += e ? e : "ошибка чтения";
    }
    sqlite3_finalize(st);
    return ok;
}

int Database::openChecked(const std::string& path, std::string& report) {
    report.clear();

    if (!open(path)) {
        // Файл не открылся (например, это не база данных) — отложить и создать новую
        const std::string broken = path + ".broken-" + nowStamp();
        const bool moved = (std::rename(path.c_str(), broken.c_str()) == 0);
        if (!open(path)) return -1;
        report = moved ? ("база не открылась, старая сохранена как " + broken)
                       : "база не открылась, создать новую не удалось";
        return 2;
    }

    std::string problems;
    bool busy = false;
    if (quickCheck(problems, busy)) return 0;

    // База занята другим процессом — это не порча, файл не трогаем
    if (busy) { report = "база занята другим процессом: " + problems; return 0; }

    report = "проверка целостности: " + problems;

    // 1. Индексы — частый след аварийного завершения
    if (exec("REINDEX") && quickCheck(problems, busy)) {
        report += "; индексы перестроены";
        return 1;
    }

    // 2. Полная пересборка файла
    if (exec("VACUUM") && quickCheck(problems, busy)) {
        report += "; база пересобрана";
        return 1;
    }

    // 3. Не помогло — откладываем повреждённый файл и начинаем с новой базы
    const std::string broken = path + ".broken-" + nowStamp();
    close();
    const bool moved = (std::rename(path.c_str(), broken.c_str()) == 0);
    if (!open(path)) return -1;
    report += moved ? ("; восстановить не удалось, старая база сохранена как " + broken +
                       ", создана новая")
                    : "; восстановить не удалось, создана новая база";
    return 2;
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

namespace {

bool tableExists(sqlite3* db, const char* table) {
    sqlite3_stmt* stmt = nullptr;
    std::string sql = std::string("SELECT count(*) FROM sqlite_master WHERE type='table' AND name='") + table + "'";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) found = sqlite3_column_int(stmt, 0) > 0;
    sqlite3_finalize(stmt);
    return found;
}

bool columnExists(sqlite3* db, const char* table, const char* column) {
    std::string sql = std::string("PRAGMA table_info(") + table + ")";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    bool found = false;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        if (name && std::string(name) == column) { found = true; break; }
    }
    sqlite3_finalize(stmt);
    return found;
}

// Добавить колонку, если её ещё нет (мягкая миграция старых баз)
bool ensureColumn(sqlite3* db, const char* table, const char* column, const char* ddl) {
    if (!tableExists(db, table)) return true;
    if (columnExists(db, table, column)) return true;

    std::string sql = std::string("ALTER TABLE ") + table + " ADD COLUMN " + ddl;
    char* err = nullptr;
    int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err);
    if (err) sqlite3_free(err);
    return rc == SQLITE_OK;
}

// Пересобрать exclusions, если в старой схеме mode_id был обязательным:
// предупреждение может относиться к материалу в целом, без привязки к режиму.
bool rebuildExclusionsIfNeeded(sqlite3* db) {
    sqlite3_stmt* stmt = nullptr;
    const char* q =
        "SELECT sql FROM sqlite_master WHERE type='table' AND name='exclusions'";
    if (sqlite3_prepare_v2(db, q, -1, &stmt, nullptr) != SQLITE_OK) return true;

    std::string ddl;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* s = sqlite3_column_text(stmt, 0);
        if (s) ddl = reinterpret_cast<const char*>(s);
    }
    sqlite3_finalize(stmt);

    if (ddl.empty()) return true;
    if (ddl.find("mode_id     INTEGER NOT NULL") == std::string::npos) return true;

    const char* migration =
        "BEGIN;"
        "ALTER TABLE exclusions RENAME TO exclusions_old;"
        "CREATE TABLE exclusions ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  material_id INTEGER NOT NULL REFERENCES materials(id),"
        "  mode_id INTEGER REFERENCES modes(id),"
        "  temp_from INTEGER NOT NULL,"
        "  temp_to INTEGER NOT NULL,"
        "  kind TEXT NOT NULL DEFAULT '',"
        "  warning TEXT NOT NULL,"
        "  trust TEXT NOT NULL DEFAULT '',"
        "  source TEXT NOT NULL DEFAULT ''"
        ");"
        "INSERT INTO exclusions (id, material_id, mode_id, temp_from, temp_to, warning)"
        "  SELECT id, material_id, NULLIF(mode_id, 0), temp_from, temp_to, warning"
        "  FROM exclusions_old;"
        "DROP TABLE exclusions_old;"
        "COMMIT;";

    char* err = nullptr;
    int rc = sqlite3_exec(db, migration, nullptr, nullptr, &err);
    if (err) sqlite3_free(err);
    return rc == SQLITE_OK;
}

// Каналы связи (RTU/TCP): в базах прежних версий их нет, а у печей были
// свои host/port. Создаём таблицу, добавляем devices.connection_id и один раз
// переносим найденные TCP-адреса в каналы, чтобы рабочая база не поехала.
bool ensureConnections(sqlite3* db) {
    const bool hadTable  = tableExists(db, "connections");
    const bool hadColumn = columnExists(db, "devices", "connection_id");

    const char* ddl =
        "CREATE TABLE IF NOT EXISTS connections ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name TEXT NOT NULL DEFAULT '',"
        "  kind INTEGER NOT NULL DEFAULT 0 CHECK(kind IN (0,1)),"
        "  host TEXT NOT NULL DEFAULT '',"
        "  port INTEGER NOT NULL DEFAULT 502,"
        "  com_port TEXT NOT NULL DEFAULT 'COM1',"
        "  baud INTEGER NOT NULL DEFAULT 9600,"
        "  data_bits INTEGER NOT NULL DEFAULT 8,"
        "  parity INTEGER NOT NULL DEFAULT 0,"
        "  stop_bits INTEGER NOT NULL DEFAULT 1,"
        "  timeout_ms INTEGER NOT NULL DEFAULT 1000,"
        "  enable INTEGER NOT NULL DEFAULT 1 CHECK(enable IN (0,1)),"
        "  sort_order INTEGER NOT NULL DEFAULT 0,"
        "  notes TEXT"
        ");";

    char* err = nullptr;
    if (sqlite3_exec(db, ddl, nullptr, nullptr, &err) != SQLITE_OK) {
        if (err) sqlite3_free(err);
        return false;
    }

    if (!ensureColumn(db, "devices", "connection_id",
                      "connection_id INTEGER REFERENCES connections(id)"))
        return false;

    // Переносим адреса только при первом появлении каналов
    if (hadTable && hadColumn) return true;
    if (!tableExists(db, "devices")) return true;

    const char* backfill =
        "BEGIN;"
        "INSERT INTO connections (name, kind, host, port, sort_order)"
        "  SELECT 'TCP ' || host || ':' || port, 0, host, port, 0"
        "  FROM devices WHERE host <> '' AND connection_id IS NULL"
        "  GROUP BY host, port;"
        "UPDATE devices SET connection_id = ("
        "  SELECT c.id FROM connections c"
        "  WHERE c.kind = 0 AND c.host = devices.host AND c.port = devices.port)"
        " WHERE host <> '' AND connection_id IS NULL;"
        "COMMIT;";

    err = nullptr;
    if (sqlite3_exec(db, backfill, nullptr, nullptr, &err) != SQLITE_OK) {
        if (err) sqlite3_free(err);
        return false;
    }
    return true;
}

bool rebuildDefaultRoutesIfNeeded(sqlite3* db) {
    sqlite3_stmt* stmt = nullptr;
    const char* q =
        "SELECT sql FROM sqlite_master WHERE type='table' AND name='default_routes'";
    if (sqlite3_prepare_v2(db, q, -1, &stmt, nullptr) != SQLITE_OK) return true;

    std::string ddl;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* s = sqlite3_column_text(stmt, 0);
        if (s) ddl = reinterpret_cast<const char*>(s);
    }
    sqlite3_finalize(stmt);

    if (ddl.empty()) return true;
    // В новой схеме уникальность составная, в старой — «name ... UNIQUE»
    if (ddl.find("UNIQUE(material_id, name)") != std::string::npos) return true;
    if (ddl.find("NOT NULL UNIQUE") == std::string::npos) return true;

    const char* migration =
        "BEGIN;"
        "ALTER TABLE default_routes RENAME TO default_routes_old;"
        "CREATE TABLE default_routes ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name TEXT NOT NULL,"
        "  material_id INTEGER NOT NULL REFERENCES materials(id),"
        "  hard_min INTEGER NOT NULL,"
        "  hard_max INTEGER NOT NULL,"
        "  op1_id INTEGER NOT NULL REFERENCES defaults(id),"
        "  op2_id INTEGER REFERENCES defaults(id),"
        "  op3_id INTEGER REFERENCES defaults(id),"
        "  purpose TEXT,"
        "  notes TEXT,"
        "  hidden INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),"
        "  created_at TEXT NOT NULL DEFAULT (datetime('now')),"
        "  UNIQUE(material_id, name)"
        ");"
        "INSERT INTO default_routes (id, name, material_id, hard_min, hard_max,"
        "  op1_id, op2_id, op3_id, purpose, notes, hidden, created_at)"
        "  SELECT id, name, material_id, hard_min, hard_max,"
        "  op1_id, op2_id, op3_id, purpose, notes, hidden, created_at"
        "  FROM default_routes_old;"
        "DROP TABLE default_routes_old;"
        "COMMIT;";

    char* err = nullptr;
    int rc = sqlite3_exec(db, migration, nullptr, nullptr, &err);
    if (err) sqlite3_free(err);
    return rc == SQLITE_OK;
}

} // namespace

bool Database::initSchema() {
    if (!db_) { last_error_ = "database is not open"; return false; }

    // 1. Есть ли уже таблица users?
    bool exists = tableExists(db_, "users");

    // 2. Если нет - создаём схему целиком
    if (!exists) {
        if (!exec(SCHEMA_SQL)) return false;

        // Печи 1..8: имена кладём в UTF-8 (в SQL-схеме кириллицу держать нельзя -
        // строки в exe в CP1251, и в базу попали бы неверные байты)
        static const wxCSConv cp1251(wxT("CP1251"));
        for (int i = 1; i <= 8; ++i) {
            sqlite3_stmt* ins = nullptr;
            if (sqlite3_prepare_v2(db_,
                    "INSERT INTO devices (id, name, sort_order, enable) VALUES (?,?,?,0)",
                    -1, &ins, nullptr) == SQLITE_OK) {
                wxString nmW(wxString("Печь ", cp1251));
                nmW << i;
                const std::string nm = nmW.utf8_string();
                sqlite3_bind_int (ins, 1, i);
                sqlite3_bind_text(ins, 2, nm.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int (ins, 3, i);
                sqlite3_step(ins);
                sqlite3_finalize(ins);
            }
        }
    }

    // 2b. Мягкая миграция: в базах прежних версий у рецептов нет hidden.
    //     Удаления рецептов не предусмотрено — только скрытие, чтобы
    //     не ломать ссылки из карт.
    if (tableExists(db_, "parts") && !columnExists(db_, "parts", "hidden")) {
        if (!exec("ALTER TABLE parts ADD COLUMN hidden INTEGER NOT NULL DEFAULT 0")) return false;
    }

    // 2b-геометрия. Размеры и положение окон: таблица появилась позже
    //     остальных, поэтому создаём её и в старых базах.
    if (!exec("CREATE TABLE IF NOT EXISTS window_sizes ("
              "  name TEXT PRIMARY KEY,"
              "  x INTEGER NOT NULL DEFAULT -1,"
              "  y INTEGER NOT NULL DEFAULT -1,"
              "  width INTEGER NOT NULL,"
              "  height INTEGER NOT NULL,"
              "  updated_at TEXT NOT NULL DEFAULT (datetime('now'))"
              ")")) return false;

    // Таблица заданий планировщика «Прогрев печи» (появилась в 0.4.48).
    if (!exec("CREATE TABLE IF NOT EXISTS warmup_tasks ("
              "  device_id INTEGER PRIMARY KEY CHECK(device_id BETWEEN 1 AND 8),"
              "  slot INTEGER NOT NULL CHECK(slot BETWEEN 1 AND 3),"
              "  temp INTEGER NOT NULL,"
              "  ramp_min INTEGER NOT NULL,"
              "  hold_min INTEGER NOT NULL,"
              "  extra_min INTEGER NOT NULL,"
              "  start_at INTEGER NOT NULL,"
              "  ready_at INTEGER NOT NULL,"
              "  started_at INTEGER NOT NULL DEFAULT 0,"
              "  status TEXT NOT NULL DEFAULT 'armed',"
              "  message TEXT NOT NULL DEFAULT '',"
              "  created_at INTEGER NOT NULL,"
              "  updated_at INTEGER NOT NULL"
              ")")) return false;

    // 2b-уставка. Прибор хранит уставку в десятых долях градуса
    // (8967 = 896.7 °C), а до исправления в телеметрию писались сырые
    // регистры. Правим один раз: значений выше 2000 °C у печи быть не может.
    {
        if (!exec("UPDATE telemetry SET setpoint = setpoint / 10.0 "
                  "WHERE setpoint IS NOT NULL AND setpoint > 2000"))
            return false;
        if (sqlite3_changes(db_) > 0)
            Logger::info(wxString::Format(
                "Телеметрия: уставка исправлена в %d записях (десятые доли)",
                sqlite3_changes(db_)).ToStdString());
    }

    // 2c. Мягкая миграция полей справочников (шаблоны, точки отпуска, запреты).
    // В старых базах нет целевой уставки шага — добавляем nullable-колонку.
    if (!ensureColumn(db_, "telemetry", "target_setpoint", "target_setpoint REAL"))
        return false;

    {
        struct { const char* table; const char* column; const char* ddl; } cols[] = {
            { "defaults",   "hard_min",   "hard_min INTEGER NOT NULL DEFAULT 0" },
            { "defaults",   "hard_max",   "hard_max INTEGER NOT NULL DEFAULT 0" },
            { "defaults",   "hard_sign",  "hard_sign TEXT NOT NULL DEFAULT ''" },
            { "curves",     "mode_id",    "mode_id INTEGER NOT NULL DEFAULT 0" },
            { "curves",     "hard_min",   "hard_min INTEGER NOT NULL DEFAULT 0" },
            { "curves",     "hard_max",   "hard_max INTEGER NOT NULL DEFAULT 0" },
            { "curves",     "hold_h",     "hold_h REAL NOT NULL DEFAULT 0" },
            { "curves",     "section_mm", "section_mm INTEGER NOT NULL DEFAULT 0" },
            { "curves",     "quench",     "quench TEXT NOT NULL DEFAULT ''" },
            { "curves",     "status",     "status TEXT NOT NULL DEFAULT 'active'" },
            { "exclusions", "mode_id",    "mode_id INTEGER NOT NULL DEFAULT 0" },
            { "exclusions", "kind",       "kind TEXT NOT NULL DEFAULT ''" },
            { "exclusions", "trust",      "trust TEXT NOT NULL DEFAULT ''" },
            { "exclusions", "source",     "source TEXT NOT NULL DEFAULT ''" },
            { "devices",    "service",    "service INTEGER NOT NULL DEFAULT 1" },
            { "devices",    "recovery_sec", "recovery_sec INTEGER NOT NULL DEFAULT 30" },
            { "devices",    "max_temp",   "max_temp REAL NOT NULL DEFAULT 0" },
            { "devices",    "pid_test_no", "pid_test_no INTEGER NOT NULL DEFAULT 0" },
            { "devices",    "pid_setpoint", "pid_setpoint REAL NOT NULL DEFAULT 0" },
            { "devices",    "pid_hys",    "pid_hys REAL NOT NULL DEFAULT 1" },
            { "devices",    "pid_thp",    "pid_thp REAL NOT NULL DEFAULT 1" },
            { "devices",    "pid_tl",     "pid_tl REAL NOT NULL DEFAULT 0.05" },
            { "devices",    "pid_max_time_min", "pid_max_time_min INTEGER NOT NULL DEFAULT 240" },
            { "devices",    "pid_min_cycles",   "pid_min_cycles INTEGER NOT NULL DEFAULT 3" },
            { "devices",    "pid_auto_cycles",  "pid_auto_cycles INTEGER NOT NULL DEFAULT 1" },
            { "devices",    "pid_preheat_enabled", "pid_preheat_enabled INTEGER NOT NULL DEFAULT 1" },
            { "devices",    "pid_preheat_temp", "pid_preheat_temp REAL NOT NULL DEFAULT 0" },
            { "devices",    "pid_preheat_ramp_min", "pid_preheat_ramp_min INTEGER NOT NULL DEFAULT 30" },
            { "devices",    "pid_preheat_hold_min", "pid_preheat_hold_min INTEGER NOT NULL DEFAULT 15" },
            { "devices",    "pid_last_result",  "pid_last_result TEXT NOT NULL DEFAULT ''" },
            { "devices",    "warmup_temp", "warmup_temp INTEGER NOT NULL DEFAULT 400" },
            { "devices",    "warmup_ramp_min", "warmup_ramp_min INTEGER NOT NULL DEFAULT 60" },
            { "devices",    "warmup_hold_min", "warmup_hold_min INTEGER NOT NULL DEFAULT 120" },
            { "devices",    "warmup_extra_min", "warmup_extra_min INTEGER NOT NULL DEFAULT 20" },
            { "devices",    "warmup_slot", "warmup_slot INTEGER NOT NULL DEFAULT 3" },
            { "devices",    "warmup_ready_min", "warmup_ready_min INTEGER NOT NULL DEFAULT 510" },
            { "telemetry",  "pid_test_no", "pid_test_no INTEGER NOT NULL DEFAULT 0" },
            { "telemetry",  "mode",       "mode INTEGER" },
            { "telemetry",  "program",    "program INTEGER" },
            { "telemetry",  "step",       "step INTEGER" },
        };
        for (const auto& c : cols)
            if (!ensureColumn(db_, c.table, c.column, c.ddl)) return false;
    }

    // 2d. Уникальность справочных карт — по паре (материал, название)
    if (!rebuildDefaultRoutesIfNeeded(db_)) return false;

    // 2e. Предупреждения могут быть без привязки к режиму
    if (!rebuildExclusionsIfNeeded(db_)) return false;

    // 2f. Каналы связи (RTU/TCP) + перенос старых host/port в каналы
    if (!ensureConnections(db_)) return false;

    // 2g. Настройки онлайн-обновлений (в базах прежних версий этих колонок нет)
    {
        struct { const char* column; const char* ddl; } cols[] = {
            { "update_url", "update_url TEXT NOT NULL DEFAULT ''" },
            { "update_mode", "update_mode TEXT NOT NULL DEFAULT 'start'" },
            { "update_last_check", "update_last_check INTEGER NOT NULL DEFAULT 0" },
            { "update_last_run_version", "update_last_run_version TEXT NOT NULL DEFAULT ''" },
            { "update_last_run_build", "update_last_run_build INTEGER NOT NULL DEFAULT 0" },
            { "update_pending_version", "update_pending_version TEXT NOT NULL DEFAULT ''" },
            { "update_pending_changes", "update_pending_changes TEXT NOT NULL DEFAULT ''" },
            { "read_attempts", "read_attempts INTEGER NOT NULL DEFAULT 3 CHECK(read_attempts BETWEEN 1 AND 5)" },
            { "telemetry_temp_max", "telemetry_temp_max INTEGER NOT NULL DEFAULT 1300" },
            { "telemetry_show_power", "telemetry_show_power INTEGER NOT NULL DEFAULT 1" },
            { "installation_id", "installation_id TEXT NOT NULL DEFAULT ''" },
            { "send_stats", "send_stats INTEGER NOT NULL DEFAULT 1 CHECK(send_stats IN (0,1))" },
            { "stats_consent_version", "stats_consent_version INTEGER NOT NULL DEFAULT 0" },
            { "stats_last_sent", "stats_last_sent INTEGER NOT NULL DEFAULT 0" },
        };
        for (const auto& c : cols)
            if (!ensureColumn(db_, "app_settings", c.column, c.ddl)) return false;
    }

    // 2h. Согласие на статистику: по умолчанию включено. Версия 1 текста согласия
    //     применяется один раз и для новых баз, и для баз тестовой сборки 18
    //     (там send_stats по умолчанию был 0). После этого явный выбор
    //     пользователя (в т.ч. снятая галочка) не перезаписывается.
    {
        sqlite3_stmt* st = nullptr;
        int consentVersion = 0;
        if (sqlite3_prepare_v2(db_,
                "SELECT stats_consent_version FROM app_settings WHERE id=1",
                -1, &st, nullptr) == SQLITE_OK) {
            if (sqlite3_step(st) == SQLITE_ROW)
                consentVersion = sqlite3_column_int(st, 0);
            sqlite3_finalize(st);
        }
        if (consentVersion < 1) {
            if (!exec("UPDATE app_settings SET send_stats=1, "
                      "stats_consent_version=1 WHERE id=1")) return false;
        }
    }

    // 2i. Старые значения update_url (ссылка Яндекс.Диска) больше не являются
    //     пользовательской настройкой: список источников встроен в программу,
    //     а в колонке хранится только необязательный путь к локальной папке.
    if (!exec("UPDATE app_settings SET update_url = '' "
              "WHERE update_url LIKE 'http://%' OR update_url LIKE 'https://%'"))
        return false;

    // 3. Заполнение event_types, если пусто
    {
        sqlite3_stmt* check = nullptr;
        sqlite3_prepare_v2(db_, "SELECT count(*) FROM event_types", -1, &check, nullptr);
        int cnt = 0;
        if (sqlite3_step(check) == SQLITE_ROW) cnt = sqlite3_column_int(check, 0);
        sqlite3_finalize(check);

        if (cnt == 0) {
            struct { int id; const char* name; } events[] = {
                {  1, "Вход в систему" },
                {  2, "Выход из системы" },
                {  3, "Отмена входа" },
                {  4, "Создан пользователь" },
                {  5, "Изменён пользователь" },
                {  6, "Скрыт пользователь" },
                {  7, "Восстановлен пользователь" },
                {  8, "Сменён пароль" },
                { 10, "Создан материал" },
                { 11, "Изменён материал" },
                { 12, "Скрыт материал" },
                { 13, "Восстановлен материал" },
                { 14, "Создан режим" },
                { 15, "Изменён режим" },
                { 16, "Скрыт режим" },
                { 17, "Восстановлен режим" },
                { 18, "Создана среда" },
                { 19, "Изменена среда" },
                { 20, "Скрыта среда" },
                { 21, "Восстановлена среда" },
                { 22, "Создан шаблон" },
                { 23, "Изменён шаблон" },
                { 24, "Скрыт шаблон" },
                { 25, "Восстановлен шаблон" },
                { 30, "Создан рецепт" },
                { 31, "Изменён рецепт" },
                { 32, "Удалён рецепт" },
                { 33, "Создан рецепт (копия)" },
                { 34, "Скрыт рецепт" },
                { 35, "Восстановлен рецепт" },
                { 40, "Изменены настройки печи" },
                { 41, "Загрузка программы" },
                { 42, "Запуск программы" },
                { 43, "Остановка программы" },
                { 44, "Ошибка команды" },
                { 45, "Потеря связи с печью" },
                { 46, "Восстановление связи с печью" },
                { 47, "Авария печи" },
                { 50, "Изменены общие настройки" },
                { 51, "Импорт справочников" },
                { 52, "Справочная карта" },
                { 53, "Точка отпуска" },
                { 54, "Запрещённая зона" },
                { 55, "Интерфейс связи" },
                { 56, "Обслуживание печи" },
                { 57, "Связь установлена" },
                { 58, "Экспорт справочников" },
                { 59, "Экспорт телеметрии" },
                { 65, "Экспорт рецептов" },
                { 66, "Экспорт технологических карт" },
                { 67, "Импорт рецептов" },
                { 68, "Импорт технологических карт" },
                { 69, "Экспорт настроек" },
                { 70, "Импорт настроек" },
                { 71, "ПИД: старт теста" },
                { 72, "ПИД: рекомендация" },
                { 73, "ПИД: тест прерван" },
                { 74, "ПИД: недостаточно данных" },
                { 75, "Прогрев: запланирован" },
                { 76, "Прогрев: отменён" },
                { 77, "Прогрев: запущен" },
                { 78, "Прогрев: прерван" },
                { 79, "Прогрев: завершён" },
                { 80, "Прогрев: ошибка" },
                { 81, "Сбой опроса печи" },
                { 82, "Запуск HeatControl" },
                { 83, "Обновление программы" },
                { 84, "Изменены настройки устройства" },
                { 85, "Потеря связи с устройством" },
                { 86, "Восстановление связи с устройством" },
                { 87, "Авария устройства" },
                { 88, "Обслуживание устройства" },
                { 89, "Сбой опроса устройства" },
                { 60, "Прочее событие 1" },
                { 61, "Прочее событие 2" },
                { 62, "Прочее событие 3" },
                { 63, "Прочее событие 4" },
                { 64, "Прочее событие 5" },
            };

            sqlite3_stmt* ins = nullptr;
            sqlite3_prepare_v2(db_,
                "INSERT INTO event_types (id, name) VALUES (?, ?)",
                -1, &ins, nullptr);
            for (const auto& e : events) {
                std::string utf8 = wxString(e.name).utf8_string();
                sqlite3_reset(ins);
                sqlite3_bind_int (ins, 1, e.id);
                sqlite3_bind_text(ins, 2, utf8.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(ins);
            }
            sqlite3_finalize(ins);
        }
    }

    // 3b. Досев кодов событий, появившихся после создания базы.
    //     INSERT OR IGNORE не трогает уже существующие записи.
    {
        struct { int id; const char* name; } extra[] = {
            { 34, "Скрыт рецепт" },
            { 35, "Восстановлен рецепт" },
            { 52, "Справочная карта" },
            { 53, "Точка отпуска" },
            { 54, "Запрещённая зона" },
            { 55, "Интерфейс связи" },
            { 56, "Обслуживание печи" },
            { 57, "Связь установлена" },
            { 58, "Экспорт справочников" },
            { 59, "Экспорт телеметрии" },
            { 65, "Экспорт рецептов" },
            { 66, "Экспорт технологических карт" },
            { 67, "Импорт рецептов" },
            { 68, "Импорт технологических карт" },
            { 69, "Экспорт настроек" },
            { 70, "Импорт настроек" },
            { 71, "ПИД: старт теста" },
            { 72, "ПИД: рекомендация" },
            { 73, "ПИД: тест прерван" },
            { 74, "ПИД: недостаточно данных" },
            { 75, "Прогрев: запланирован" },
            { 76, "Прогрев: отменён" },
            { 77, "Прогрев: запущен" },
            { 78, "Прогрев: прерван" },
            { 79, "Прогрев: завершён" },
            { 80, "Прогрев: ошибка" },
            { 81, "Сбой опроса печи" },
            { 82, "Запуск HeatControl" },
            { 83, "Обновление программы" },
            { 84, "Изменены настройки устройства" },
            { 85, "Потеря связи с устройством" },
            { 86, "Восстановление связи с устройством" },
            { 87, "Авария устройства" },
            { 88, "Обслуживание устройства" },
            { 89, "Сбой опроса устройства" },
        };
        sqlite3_stmt* ins = nullptr;
        if (sqlite3_prepare_v2(db_,
                "INSERT OR IGNORE INTO event_types (id, name) VALUES (?, ?)",
                -1, &ins, nullptr) == SQLITE_OK) {
            for (const auto& e : extra) {
                std::string utf8 = wxString(e.name).utf8_string();
                sqlite3_reset(ins);
                sqlite3_bind_int (ins, 1, e.id);
                sqlite3_bind_text(ins, 2, utf8.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(ins);
            }
            sqlite3_finalize(ins);
        }
    }

    // 4. Если нет ни одного пользователя - создаём admin/admin
    {
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db_, "SELECT count(*) FROM users", -1, &stmt, nullptr);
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
    }

    // 5. Имена печей из баз прежних версий могли попасть в CP1251
    //    (стартовое заполнение) - переводим такие строки в UTF-8
    {
        struct Fix { int id; std::string name; };
        std::vector<Fix> brokenNames;
        static const wxCSConv cp1251(wxT("CP1251"));

        sqlite3_stmt* sel = nullptr;
        if (sqlite3_prepare_v2(db_, "SELECT id, name FROM devices", -1, &sel, nullptr) == SQLITE_OK) {
            while (sqlite3_step(sel) == SQLITE_ROW) {
                const unsigned char* t = sqlite3_column_text(sel, 1);
                const std::string name = t ? reinterpret_cast<const char*>(t) : "";
                if (!name.empty() && !isValidUtf8(name))
                    brokenNames.push_back({ sqlite3_column_int(sel, 0),
                                            wxString(name.c_str(), cp1251).utf8_string() });
            }
            sqlite3_finalize(sel);
        }

        for (const auto& f : brokenNames) {
            sqlite3_stmt* up = nullptr;
            if (sqlite3_prepare_v2(db_, "UPDATE devices SET name=? WHERE id=?",
                                   -1, &up, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(up, 1, f.name.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int (up, 2, f.id);
                sqlite3_step(up);
                sqlite3_finalize(up);
            }
            Logger::info(wxString::Format("Имя печи %d переведено из CP1251 в UTF-8", f.id).ToStdString());
        }
    }

    return true;
}

// ============================================================
//  Совместимость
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
