#pragma once

#include <wx/datetime.h>
#include <wx/string.h>
#include <map>
#include <string>
#include <vector>

#include "data/Models.h"
#include "modbus/DeviceEvents.h"
#include "modbus/DeviceState.h"
#include "services/EventLog.h"

class Database;
class DeviceManager;

// ============================================================
//  Планировщик «Прогрев печи».
//
//  Задание хранится в таблице warmup_tasks (одно на печь).
//  Программа в прибор НЕ загружается заранее: в момент старта
//  планировщик проверяет состояние, пишет два шага в выбранный слот
//  и запускает программу. При сбое связи на старте попытки идут в
//  пределах devices.recovery_sec.
// ============================================================
class WarmupScheduler {
public:
    struct Notice {
        int      deviceId = 0;
        wxString text;
        bool     error = false;
    };

    WarmupScheduler(Database& db, DeviceManager& devices);

    // Вызывается из таймера UI (примерно раз в секунду).
    void tick();

    // Взвести задание (или заменить ожидающее). status = armed.
    bool arm(const WarmupTask& task, wxString& error);

    // Снять задание (ожидающее, идущее или ошибку). Stop печи отправляет UI.
    bool cancel(int deviceId, const wxString& reason);

    // Убрать красную иконку ошибки (пользователь подтвердил).
    bool clearError(int deviceId);

    bool getTask(int deviceId, WarmupTask& out) const;
    std::vector<WarmupTask> listTasks() const;

    bool isActive(int deviceId) const;
    bool isRunningOrStarting(int deviceId) const;
    bool hasAnyActive() const;
    int  recoverySec(int deviceId) const;

    // Результат команды из ChannelThread. true — результат принадлежит
    // планировщику и обработан (UI не должен показывать модальное окно).
    bool onCommandResult(const CommandResult& res);

    bool takeNotice(Notice& out);

    unsigned long long revision() const { return revision_; }

    // ---- чистые помощники (тестируются отдельно) ----
    // Два шага программы прогрева (остальные три — пустые):
    //   1) T, выход T0, выдержка dT
    //   2) T, выход 0, выдержка extra
    static std::vector<Step> stepsFor(const WarmupTask& task);

    // Активна ли в приборе именно наша программа прогрева.
    static bool matchesRunning(const WarmupTask& task, const DeviceState& state);

    // Ближайший момент готовности с временем суток readyMinOfDay,
    // для которого старт (готовность − totalMinutes) ещё впереди now.
    static wxDateTime nextOccurrence(int readyMinOfDay, int totalMinutes,
                                     const wxDateTime& now);

private:
    struct Runtime {
        bool        cmdPending = false;
        int         pendingType = 0;   // static_cast<int>(CommandType)
        long long   nextRetryAt = 0;   // unix-сек
        bool        attempted = false;
        std::string lastError;
    };

    static std::vector<WarmupTask> loadTasks(Database& db);
    static bool loadTask(Database& db, int deviceId, WarmupTask& out);
    static bool saveTask(Database& db, const WarmupTask& task);
    static bool deleteTask(Database& db, int deviceId);

    void attemptStart(const WarmupTask& task, long long now);
    void markRunning(WarmupTask& task, long long now);
    void failTask(WarmupTask& task, const wxString& message, long long now);
    void removeTask(WarmupTask& task, EventType eventType,
                    const wxString& details, long long now);
    void pushNotice(int deviceId, const wxString& text, bool error);
    void bump() { ++revision_; }

    Database&      db_;
    DeviceManager& devices_;
    std::map<int, Runtime> runtime_;
    std::vector<Notice> notices_;
    unsigned long long revision_ = 1;
    bool firstTick_ = true;
};
