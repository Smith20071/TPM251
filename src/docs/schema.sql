-- ============================================================
--  HeatControl — схема базы данных SQLite
--  Версия: 1.0
--  Дата: 2026-11-29
-- ============================================================
--  Соглашения:
--   • Имена таблиц и полей — латиница, нижний регистр.
--   • Поле-ссылка называется <имя_таблицы>_id.
--   • Первичный ключ везде называется id (кроме settings, там key).
--   • Поле времени везде называется created_at (ISO 8601).
--   • Флаг «скрыт» — hidden INTEGER 0/1 (физически не удаляется).
--   • Время в шагах — в минутах (rate_min, hold_min).
--   • Температура в шагах — целые °C (temp).
-- ============================================================

PRAGMA foreign_keys = ON;

-- ------------------------------------------------------------
--  users — пользователи системы
-- ------------------------------------------------------------
CREATE TABLE users (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,                     -- логин
    password   TEXT    NOT NULL,                            -- SHA-256 хеш пароля
    is_admin   INTEGER NOT NULL DEFAULT 0 CHECK(is_admin IN (0,1)),
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ------------------------------------------------------------
--  materials — справочник марок стали
-- ------------------------------------------------------------
CREATE TABLE materials (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,                     -- «40Х», «Ст45», «У8»
    sort_order INTEGER NOT NULL DEFAULT 0,                  -- неуникальный, для ручной сортировки
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ------------------------------------------------------------
--  modes — справочник режимов термообработки
-- ------------------------------------------------------------
CREATE TABLE modes (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,                     -- «Закалка», «Отпуск», «Отжиг», «Нормализация»
    sort_order INTEGER NOT NULL DEFAULT 0,
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ------------------------------------------------------------
--  cooling — справочник сред охлаждения
-- ------------------------------------------------------------
CREATE TABLE cooling (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT    NOT NULL UNIQUE,                     -- «Масло», «Вода», «Воздух», «С печью», «На выбор пользователя»
    sort_order INTEGER NOT NULL DEFAULT 0,
    hidden     INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes      TEXT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ------------------------------------------------------------
--  parts — рецепты (детали)
-- ------------------------------------------------------------
CREATE TABLE parts (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL,                           -- ≤255 символов UTF-8; версия указывается здесь же
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER NOT NULL REFERENCES modes(id),
    cooling_id  INTEGER NOT NULL REFERENCES cooling(id),
    thickness   REAL,                                       -- толщина стенки, мм (NULL = не указана)
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    updated_at  TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- ------------------------------------------------------------
--  steps — шаги рецепта (1..5, физическое ограничение ТРМ251)
-- ------------------------------------------------------------
CREATE TABLE steps (
    id       INTEGER PRIMARY KEY AUTOINCREMENT,
    part_id  INTEGER NOT NULL REFERENCES parts(id) ON DELETE CASCADE,
    number   INTEGER NOT NULL CHECK(number BETWEEN 1 AND 5),
    temp     INTEGER NOT NULL,                              -- целевая температура, °C (целое)
    rate_min INTEGER NOT NULL DEFAULT 0,                    -- время выхода на температуру, минуты
    hold_min INTEGER NOT NULL DEFAULT 0,                    -- время выдержки, минуты
    UNIQUE(part_id, number)
);

-- ------------------------------------------------------------
--  defaults — шаблоны «марка + режим + среда» (справочник значений по умолчанию)
-- ------------------------------------------------------------
CREATE TABLE defaults (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT    NOT NULL,                           -- «Закалка в масле», «Закалка в воде»
    material_id INTEGER NOT NULL REFERENCES materials(id),
    mode_id     INTEGER NOT NULL REFERENCES modes(id),
    cooling_id  INTEGER NOT NULL REFERENCES cooling(id),
    hidden      INTEGER NOT NULL DEFAULT 0 CHECK(hidden IN (0,1)),
    notes       TEXT,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    UNIQUE(material_id, mode_id, cooling_id)
);

-- ------------------------------------------------------------
--  default_steps — шаги шаблона (1..5)
-- ------------------------------------------------------------
CREATE TABLE default_steps (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    default_id INTEGER NOT NULL REFERENCES defaults(id) ON DELETE CASCADE,
    number     INTEGER NOT NULL CHECK(number BETWEEN 1 AND 5),
    temp       INTEGER NOT NULL,
    rate_min   INTEGER NOT NULL DEFAULT 0,
    hold_min   INTEGER NOT NULL DEFAULT 0,
    UNIQUE(default_id, number)
);

-- ------------------------------------------------------------
--  log — журнал событий (запуск, останов, авария, завершение, …)
-- ------------------------------------------------------------
CREATE TABLE log (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    created_at TEXT    NOT NULL DEFAULT (datetime('now')),
    event      TEXT    NOT NULL,                            -- start / stop / done / abort / alarm / …
    details    TEXT,                                        -- «Имя: Деталь 1, Материал: 40Х13, Режим: Закалка, Шаг 1: 600/2/30, …»
    operator   INTEGER REFERENCES users(id)                 -- NULL для системных событий
);

-- ------------------------------------------------------------
--  settings — настройки приложения (key/value с типом)
-- ------------------------------------------------------------
CREATE TABLE settings (
    key      TEXT NOT NULL PRIMARY KEY,
    kind     TEXT NOT NULL CHECK(kind IN ('int','real','text')),
    val_int  INTEGER,
    val_real REAL,
    val_text TEXT,
    CHECK(
        (kind = 'int'  AND val_int  IS NOT NULL AND val_real IS NULL     AND val_text IS NULL) OR
        (kind = 'real' AND val_real IS NOT NULL AND val_int  IS NULL     AND val_text IS NULL) OR
        (kind = 'text' AND val_text IS NOT NULL AND val_int  IS NULL     AND val_real IS NULL)
    )
);

-- ------------------------------------------------------------
--  telemetry — точки температуры для графика
-- ------------------------------------------------------------
CREATE TABLE telemetry (
    id         INTEGER PRIMARY KEY,                         -- алиас rowid, без AUTOINCREMENT
    created_at TEXT    NOT NULL,
    temp       REAL    NOT NULL,                            -- °C
    setpoint   REAL,                                        -- текущая уставка, °C
    output     INTEGER                                      -- выходная мощность 0..1000
);

-- ------------------------------------------------------------
--  Индексы для частых запросов
-- ------------------------------------------------------------
CREATE INDEX idx_parts_material    ON parts(material_id);
CREATE INDEX idx_parts_mode        ON parts(mode_id);
CREATE INDEX idx_steps_part        ON steps(part_id);
CREATE INDEX idx_defaults_lookup   ON defaults(material_id, mode_id);
CREATE INDEX idx_default_steps_d   ON default_steps(default_id);
CREATE INDEX idx_log_created       ON log(created_at);
CREATE INDEX idx_log_operator      ON log(operator);
CREATE INDEX idx_telemetry_created ON telemetry(created_at);