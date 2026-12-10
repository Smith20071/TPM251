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
//  Устройство (печь). Фиксировано 8 записей, id = номер плитки.
// ============================================================
struct Device {
    int         id = 0;              // 1..8
    std::string name;                // «Печь 1» ...
    std::string host;                // IP Wi-Fi шлюза
    int         port = 502;          // TCP-порт шлюза
    int         addr = 16;           // Modbus-адрес ТРМ251
    bool        enable = false;      // подключена ли печь
    int         sort_order = 0;
    std::string notes;
    int         last_part_id = 0;    // последний выбранный рецепт (0 = нет)
    std::string updated_at;
};

// ============================================================
//  Настройки приложения (единственная запись в app_settings)
// ============================================================
struct AppSettings {
    int poll_interval_sec = 5;
    bool confirm_start = true;

    std::string last_user_name;
    int last_layout = 4;             // 1, 2, 4, 8
    int last_device_id = 0;          // 0 = не выбрана (или 1..8)
    int telemetry_scale = 10;        // масштаб графика телеметрии, мин
    std::string close_action = "tray"; // "tray" или "close"
    int history_depth_days = 30;     // глубина истории в списке запусков, дней
    bool sound_enabled = true;       // звуковое оповещение включено
    int sound_duration_sec = 300;    // длительность сигнала, сек
    int sound_volume = 70;           // громкость 0-100
    int window_x = -1;               // -1 = по центру
    int window_y = -1;
    int window_width = 900;
    int window_height = 650;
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
};