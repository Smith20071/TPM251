#pragma once
#include <wx/wx.h>
#include <wx/thread.h>
#include <atomic>
#include <mutex>
#include <queue>
#include <functional>
#include "data/Models.h"
#include "modbus/ModbusTcpClient.h"
#include "modbus/DeviceState.h"

// ============================================================
//  События для UI (шлются из потока в главный поток).
//  EVT_DEVICE_STATE — обновление снимка состояния.
//  EVT_DEVICE_COMMAND_RESULT — результат выполнения команды.
// ============================================================
wxDECLARE_EVENT(EVT_DEVICE_STATE,            wxThreadEvent);
wxDECLARE_EVENT(EVT_DEVICE_COMMAND_RESULT,   wxThreadEvent);
wxDECLARE_EVENT(EVT_DEVICE_PROGRAM_FINISHED, wxThreadEvent);
wxDECLARE_EVENT(EVT_DEVICE_ERROR,            wxThreadEvent);

// Пейлоад для EVT_DEVICE_COMMAND_RESULT
struct CommandResult {
    int         deviceId = 0;
    CommandType type = CommandType::ReadConfig;
    bool        success = false;
    std::string message;
};

// ============================================================
//  Поток одной печи. Живёт от старта приложения до его закрытия
//  (или до выключения печи в настройках).
// ============================================================
class DeviceThread : public wxThread {
public:
    DeviceThread(const Device& device, int pollIntervalSec, wxEvtHandler* sink);
    ~DeviceThread() override;

    // RAII: копирование запрещено
    DeviceThread(const DeviceThread&) = delete;
    DeviceThread& operator=(const DeviceThread&) = delete;

    // Положить команду в очередь (вызывается из UI-потока)
    void postCommand(const DeviceCommand& cmd);

    // Снимок состояния под мьютексом (вызывается из UI-потока)
    DeviceState getState() const;

    // Просьба завершиться. Ждать нужно через Wait() в деструкторе.
    void requestStop();

    int deviceId() const { return device_.id; }

protected:
    ExitCode Entry() override;

private:
    // Цикл
    void waitInterval();
    bool hasCommands();
    bool processOneCommand();    // true — что-то выполнили
    void pollOnce();             // один цикл опроса прибора

    // Отправка событий в UI
    void publishState();
    void publishCommandResult(const DeviceCommand& cmd, bool ok,
                              const std::string& msg);

    // Внутренние помощники (вызываются из потока)
    void updateState(const std::function<void(DeviceState&)>& fn);

    Device            device_;
    int               pollIntervalSec_;
    wxEvtHandler*     sink_;
    ModbusTcpClient   client_;

    mutable std::mutex        stateMutex_;
    DeviceState               state_;

    std::mutex                cmdMutex_;
    std::queue<DeviceCommand> commands_;

    std::atomic<bool>         stopFlag_;
    int prevMode_ = 0;   // предыдущий режим прибора (для обнаружения завершения)
};