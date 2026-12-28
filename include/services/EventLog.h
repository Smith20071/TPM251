#pragma once
#include <string>
#include <vector>
#include <wx/string.h>
#include "data/Models.h"

class Database;

// ============================================================
//  Типы событий (совпадают с id в таблице event_types)
// ============================================================
enum class EventType : int {
    // Пользователи (1–8)
    Login               = 1,
    Logout              = 2,
    LoginCancelled      = 3,
    UserCreated         = 4,
    UserUpdated         = 5,
    UserHidden          = 6,
    UserRestored        = 7,
    UserPasswordChanged = 8,

    // Справочники (10–25)
    MaterialCreated     = 10,
    MaterialUpdated     = 11,
    MaterialHidden      = 12,
    MaterialRestored    = 13,
    ModeCreated         = 14,
    ModeUpdated         = 15,
    ModeHidden          = 16,
    ModeRestored        = 17,
    CoolingCreated      = 18,
    CoolingUpdated      = 19,
    CoolingHidden       = 20,
    CoolingRestored     = 21,
    DefaultCreated      = 22,
    DefaultUpdated      = 23,
    DefaultHidden       = 24,
    DefaultRestored     = 25,

    // Рецепты (30–33)
    PartCreated         = 30,
    PartUpdated         = 31,
    PartDeleted         = 32,
    PartCopied          = 33,
    PartHidden          = 34,
    PartRestored        = 35,

    // Устройства и команды. Старые типы 40/45/46/47/56/81 с названиями
    // «печь» остаются в базе без изменений — история журнала не переписывается.
    // Новые события пишутся под новыми кодами 84–89 с терминологией «устройство».
    DeviceUpdated       = 84,
    ProgramLoaded       = 41,
    ProgramStarted      = 42,
    ProgramStopped      = 43,
    CommandError        = 44,
    DeviceDisconnected  = 85,
    DeviceReconnected   = 86,
    DeviceAlarm         = 87,

    // Настройки (50–51)
    SettingsUpdated     = 50,
    ImportDone          = 51,

    // Редакторы справочников (52–54)
    DefaultRouteChanged = 52,   // справочные карты (default_routes)
    CurveChanged        = 53,   // точки отпуска (curves)
    ExclusionChanged    = 54,   // запрещённые зоны (exclusions)

    // Связь (55)
    ConnectionUpdated   = 55,   // интерфейсы связи (connections)
    DeviceServiceChanged = 88,  // обслуживание устройства разрешено/запрещено
    DeviceLinkEstablished = 57, // первая связь после запуска программы
    ExportDone          = 58,   // экспорт справочников в архив
    TelemetryExportDone = 59,   // экспорт телеметрии в CSV
    ExportRecipes       = 65,   // экспорт рецептов в архив
    ExportRoutes        = 66,   // экспорт технологических карт в архив
    ImportRecipes       = 67,   // импорт рецептов из архива
    ImportRoutes        = 68,   // импорт технологических карт из архива
    ExportSettings      = 69,   // экспорт настроек в архив
    ImportSettings      = 70,   // импорт настроек из архива

    // Подбор ПИД по автоколебаниям (71–74)
    PidTestStarted      = 71,   // старт ПИД-теста
    PidRecommended      = 72,   // тест завершён, рекомендация выдана
    PidInterrupted      = 73,   // тест прерван (авария/оператор/ошибка)
    PidInsufficientData = 74,   // тест завершён без рекомендации

    // Планировщик «Прогрев печи» (75–80)
    WarmupArmed         = 75,
    WarmupCancelled     = 76,
    WarmupStarted       = 77,
    WarmupInterrupted   = 78,
    WarmupFinished      = 79,
    WarmupError         = 80,

    PollError           = 89,   // сбой опроса (подэтап/текст ошибки)
    AppStarted          = 82,   // запуск программы (версия, сборка)
    AppUpdated          = 83,   // запуск установки обновления

    // Резерв (60–64)
    Other1              = 60,
    Other2              = 61,
    Other3              = 62,
    Other4              = 63,
    Other5              = 64,
};

// ============================================================
//  Сквозной журнал событий.
// ============================================================
class EventLog {
public:
    static void init(Database* db);
    static void setUser(const User& u);

    // Запись события
    static void write(EventType type,
                      const wxString& details = "",
                      int device_id = 0);

    // Событие произошло не по действию текущего пользователя (например,
    // команда с панели прибора): в колонке «Оператор» будет пусто.
    static void writeWithoutOperator(EventType type,
                                     const wxString& details = "",
                                     int device_id = 0);

    // Последние limit записей, новые сверху
    static bool list(int limit, std::vector<LogEntry>& out);

    // Все записи журнала, новые сверху (для фильтрации в окне журнала).
    static bool listAll(std::vector<LogEntry>& out);

    static const std::string& lastError() { return last_error_; }

    // Хелперы для сборки строки изменений
    static void diff(const wxString& field, const std::string& oldV, const std::string& newV, wxString& changes);
    static void diff(const wxString& field, int oldV, int newV, wxString& changes);
    static void diff(const wxString& field, double oldV, double newV, wxString& changes);
    static void diff(const wxString& field, bool oldV, bool newV, wxString& changes);
    static void diffSteps(const std::vector<Step>& oldSteps, const std::vector<Step>& newSteps, wxString& changes);
    static wxString stepsToString(const std::vector<Step>& steps);

private:
    static void writeImpl(EventType type, const wxString& details,
                          int device_id, int operator_id);

    static Database*   db_;
    static int         user_id_;
    static std::string user_name_;
    static std::string last_error_;
};
