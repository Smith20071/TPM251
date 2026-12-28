#pragma once
#include <string>
#include <vector>

// ============================================================
//  Модели данных для HeatControl
// ============================================================

// --- Пользователи ---
struct User {
    int         id = 0;
    std::string name;
    std::string password;   // при insert — открытый текст, после успеха — хеш
    bool        is_admin = false;
    bool        hidden = false;
    std::string notes;
    std::string created_at;
};

// --- Справочники (материалы, режимы, среды охлаждения) ---
struct Material {
    int         id = 0;
    std::string name;
    std::string gost;           // «ГОСТ 1050»
    std::string group_name;     // «Конструкционная углеродистая»
    int         sort_order = 0;
    bool        hidden = false;
    std::string notes;
    std::string created_at;
};

struct Mode {
    int         id = 0;
    std::string name;
    int         sort_order = 0;
    bool        hidden = false;
    int         extra_tab = 0;    // 0 = нет вкладки, 1 = Точки, 2+ = резерв
    std::string notes;
    std::string created_at;
};

struct Cooling {
    int         id = 0;
    std::string name;
    int         sort_order = 0;
    bool        hidden = false;
    std::string notes;
    std::string created_at;
};

// ============================================================
//  Шаг рецепта (parts) — фиксированные времена, готов к запуску
// ============================================================
struct Step {
    int id = 0;
    int number = 0;       // 1..5
    int temp = 0;         // °C
    int rate_min = 0;     // время роста, мин
    int hold_min = 0;     // время выдержки, мин
};

// ============================================================
//  Шаг шаблона (defaults) — формула времени
//  time = max(min, coeff * thickness)
//  Пустые min и coeff (оба 0) = время не задано (0)
// ============================================================
struct DefaultStep {
    int   id = 0;
    int   number = 0;       // 1..5
    int   temp = 0;         // °C
    int   min_rate = 0;     // минимальное время выхода, мин
    double coeff_rate = 0;  // коэффициент выхода, мин/мм
    int   min_hold = 0;     // минимальное время выдержки, мин
    double coeff_hold = 0;  // коэффициент выдержки, мин/мм
};

// --- Рецепты (детали) ---
struct Part {
    int         id = 0;
    std::string name;
    int         material_id = 0;
    int         mode_id = 0;
    int         cooling_id = 0;
    double      thickness = 0.0;   // мм, 0 = не указана
    bool        hidden = false;    // скрыт: не виден в списках, но остаётся в базе
    std::string notes;
    std::string created_at;
    std::string updated_at;

    // Имена справочников (заполняются при SELECT с JOIN)
    std::string material_name;
    std::string mode_name;
    std::string cooling_name;

    // Шаги программы (фиксированные времена)
    std::vector<Step> steps;
};

// ============================================================
//  Шаблон (значения по умолчанию)
//  Уникальность — по имени (а не по тройке).
// ============================================================
struct Default {
    int         id = 0;
    std::string name;
    int         material_id = 0;
    int         mode_id = 0;
    int         cooling_id = 0;
    int         hard_min = 0;       // ожидаемая твёрдость после операции, HRC
    int         hard_max = 0;
    std::string hard_sign;          // «пов.», «оценка», «не нормируется» и т.п.
    bool        hidden = false;
    std::string notes;        // большой текст из справочника
    std::string created_at;

    // Имена справочников (заполняются при SELECT с JOIN)
    std::string material_name;
    std::string mode_name;
    std::string cooling_name;

    // ГОСТ и группа (из материала, для отображения в форме)
    std::string material_gost;
    std::string material_group;

    // Шаги шаблона (с формулами времени)
    std::vector<DefaultStep> steps;
};

// ============================================================
//  Кривая отпуска (точка «температура → твёрдость»)
// ============================================================
struct CurvePoint {
    int         id = 0;
    int         material_id = 0;
    int         mode_id = 0;        // режим отпуска: низкий/средний/высокий
    int         temp = 0;           // температура отпуска, °C
    double      hardness = 0.0;     // твёрдость, HRC
    int         hard_min = 0;       // справочный диапазон твёрдости для этой точки
    int         hard_max = 0;
    double      hold_h = 0.0;       // выдержка отпуска, ч
    int         section_mm = 0;     // сечение образца, мм
    std::string quench;             // условия закалки, при которых получена точка
    int         src = 0;            // 0 = пользовательская, >0 = справочная
    std::string src_name;           // «Пользовательская», «Марочник», ...
    std::string status;             // active / исключена
    std::string notes;
};

// ============================================================
//  Предупреждение (запрещённая зона)
// ============================================================
struct Exclusion {
    int         id = 0;
    int         material_id = 0;
    int         mode_id = 0;
    int         temp_from = 0;
    int         temp_to = 0;
    std::string kind;               // «Жёсткий запрет», «Условное ограничение» и т.п.
    std::string warning;            // текст предупреждения оператору
    std::string trust;              // достоверность источника
    std::string source;             // источник
};

// ============================================================
//  Шаблонная маршрутная карта (справочная)
// ============================================================
struct DefaultRoute {
    int         id = 0;
    std::string name;
    int         material_id = 0;
    int         hard_min = 0;
    int         hard_max = 0;
    int         op1_id = 0;         // ссылка на defaults
    int         op2_id = 0;         // 0 = нет
    int         op3_id = 0;         // 0 = нет
    std::string purpose;
    std::string notes;
    bool        hidden = false;
    std::string created_at;

    // Имена для отображения (заполняются JOIN)
    std::string material_name;
    std::string op1_name;
    std::string op2_name;
    std::string op3_name;
};

// ============================================================
//  Фактическая маршрутная карта (для конкретной детали)
// ============================================================
struct Route {
    int         id = 0;
    std::string name;
    int         material_id = 0;
    int         hard_target = 0;    // целевая твёрдость (одно число)
    double      thickness = 0.0;    // толщина заготовки, мм
    int         mode1_id = 0;       // скелет (режим операции 1), 0 = нет
    int         mode2_id = 0;       // скелет (режим операции 2), 0 = нет
    int         mode3_id = 0;       // скелет (режим операции 3), 0 = нет
    int         part1_id = 0;       // рецепт операции 1, 0 = нет
    int         part2_id = 0;       // рецепт операции 2, 0 = нет
    int         part3_id = 0;       // рецепт операции 3, 0 = нет
    std::string notes;
    std::string created_at;
    std::string updated_at;

    // Имена для отображения (заполняются JOIN)
    std::string material_name;
    std::string mode1_name;
    std::string mode2_name;
    std::string mode3_name;
    std::string part1_name;
    std::string part2_name;
    std::string part3_name;
};

// ============================================================
//  Устройство (печь). Фиксировано 8 записей, id = номер плитки.
// ============================================================
struct Device {
    int         id = 0;              // 1..8
    std::string name;                // «Печь 1» ...
    std::string host;                // устарело: переехало в Connection.host
    int         port = 502;          // устарело: переехало в Connection.port
    int         addr = 16;           // Modbus-адрес ТРМ251
    int         connection_id = 0;   // канал связи (0 = не настроен)
    bool        enable = false;      // печь есть в системе (настройки, админ)
    bool        service = true;      // разрешено обслуживание (галочка на плитке)
    int         recovery_sec = 30;   // сколько ждать связи перед тревогой
    // --- Подбор ПИД по автоколебаниям (вкладка «Подбор ПИД») ---
    double      max_temp = 0.0;          // защитный предел, °C; 0 = не задан
    int         pid_test_no = 0;         // скрытый счётчик испытаний печи
    double      pid_setpoint = 0.0;      // уставка теста, °C
    double      pid_hys = 1.0;           // HYS.C, °C (задаётся на приборе; заводское 1)
    double      pid_thp = 1.0;           // tHP, с (для будущего ПИД, не для CPr)
    double      pid_tl = 0.05;           // t.L, с
    int         pid_max_time_min = 240;  // максимум времени теста, мин (10..1440)
    int         pid_min_cycles = 3;      // минимум полных циклов (3..5)                   
    bool        pid_auto_cycles = true;  // автоматически решать по устойчивости           
    bool        pid_preheat_enabled = true; // шаг 1 «Прогрев» перед калибровкой
    double      pid_preheat_temp = 0.0;   // температура прогрева; 0 = авто 90 % уставки
    int         pid_preheat_ramp_min = 30; // время выхода на температуру прогрева, мин
    int         pid_preheat_hold_min = 15; // выдержка при температуре прогрева, мин
    std::string pid_last_result;         // последний результат теста (текст для вкладки) 
    // --- Планировщик «Прогрев печи» (параметры печи) ---
    int         warmup_temp = 400;        // уставка прогрева, °C
    int         warmup_ramp_min = 60;     // время выхода на уставку, мин
    int         warmup_hold_min = 120;    // основная выдержка (прогрев), мин
    int         warmup_extra_min = 20;    // доп. подогрев после готовности, мин
    int         warmup_slot = 3;          // слот ПРГ (1..3)
    int         warmup_ready_min = 510;   // время готовности, минут от полуночи (08:30)
    int         sort_order = 0;
    std::string notes;
    int         last_part_id = 0;    // последний выбранный рецепт (0 = нет)
    std::string updated_at;
};

// ============================================================
//  Задание планировщика «Прогрев печи» (одно на печь)
// ============================================================
struct WarmupTask {
    int         device_id = 0;
    int         slot = 3;
    int         temp = 400;
    int         ramp_min = 60;
    int         hold_min = 120;
    int         extra_min = 20;
    long long   start_at = 0;      // unix-время старта программы прогрева
    long long   ready_at = 0;      // unix-время готовности (начало доп. шага)
    long long   started_at = 0;    // фактический старт
    std::string status;            // armed | starting | running | error
    std::string message;           // причина ошибки/отмены
    long long   created_at = 0;
    long long   updated_at = 0;

    bool isActive() const {
        return status == "armed" || status == "starting" ||
               status == "running";
    }
};

// ============================================================
//  Канал связи. Один COM-порт (RTU) или один TCP-шлюз.
//  На одном канале может быть несколько приборов (у каждого свой адрес).
//  kind: 0 = TCP, 1 = RTU. parity: 0 = нет, 1 = чётность, 2 = нечётность.
// ============================================================
struct Connection {
    int         id = 0;
    std::string name;                // «Шлюз цеха», «Линия RS485-1»
    int         kind = 0;            // 0 = TCP, 1 = RTU

    // TCP
    std::string host;
    int         port = 502;

    // RTU
    std::string com_port = "COM1";
    int         baud = 9600;
    int         data_bits = 8;
    int         parity = 0;
    int         stop_bits = 1;
    int         timeout_ms = 1000;

    bool        enable = true;       // опрашивать канал
    int         sort_order = 0;
    std::string notes;
};

// ============================================================
//  Настройки приложения (единственная запись в app_settings)
// ============================================================
struct AppSettings {
    int poll_interval_sec = 5;
    int read_attempts = 3;          // попыток чтения блока подряд (1..5)
    bool confirm_start = true;

    std::string last_user_name;
    int last_layout = 4;             // 1, 2, 4, 8
    int last_device_id = 0;          // 0 = не выбрана (или 1..8)
    int telemetry_scale = 10;        // масштаб графика телеметрии, мин
    int telemetry_temp_max = 1300;   // верх шкалы температуры графика, °C
    bool telemetry_show_power = true; // показывать нижнюю панель мощности
    std::string close_action = "tray"; // "tray" или "close"
    int history_depth_days = 30;     // глубина истории в списке запусков, дней
    bool sound_enabled = true;       // звуковое оповещение включено
    int sound_duration_sec = 300;    // длительность сигнала, сек
    int sound_volume = 70;           // громкость 0-100
    int window_x = -1;               // -1 = по центру
    int window_y = -1;
    int window_width = 900;
    int window_height = 650;

    // Обновления программы
    // Необязательная локальная папка с update.json (источник проверяется первым).
    std::string update_local_dir;
    std::string update_mode = "start";   // "never" | "start" | "weekly"
    long long   update_last_check = 0;   // unix-время (UTC), сек
    std::string update_last_run_version; // версия, запущенная в прошлый раз
    int         update_last_run_build = 0; // номер сборки, запущенной в прошлый раз
    std::string update_pending_version;  // версия, для которой ждём показа «Что нового»
    std::string update_pending_changes;  // JSON-массив строк (changes из манифеста)

    // Идентификатор установки и разрешение на статистику
    std::string installation_id;     // 12 случайных цифр; создаётся при первом запуске
    bool send_stats = true;          // разрешение отправлять статистику (по умолчанию включено)
    long long stats_last_sent = 0;   // unix-время последней успешной отправки статистики
};

// ============================================================
//  Журнал событий
// ============================================================
struct LogEntry {
    int         id = 0;
    std::string created_at;
    int         event_id = 0;        // код события (id из event_types)
    std::string event_name;          // имя события (заполняется через JOIN)
    std::string details;
    int         operator_id = 0;
    std::string operator_name;
    int         device_id = 0;
    std::string device_name;
};

// ============================================================
//  Точка телеметрии
// ============================================================
struct TelemetryPoint {
    long long   id = 0;
    int         device_id = 0;
    std::string created_at;
    double      temp = 0.0;
    double      setpoint = 0.0;
    int         output = 0;
    bool        has_setpoint = false;
    bool        has_output = false;
    double      target_setpoint = 0.0;
    bool        has_target_setpoint = false;
    int         pid_test_no = 0;         // номер активного ПИД-теста (0 — обычная строка)
    int         mode = -1;               // режим прибора при опросе; -1 = неизвестен (старые строки)
    bool        has_mode = false;
    int         program = 0;             // номер программы прибора при опросе (0 = нет данных)
    int         step = 0;                // номер шага программы при опросе (0 = нет данных)
};
