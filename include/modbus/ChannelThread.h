#pragma once
#include <wx/wx.h>
#include <wx/thread.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <vector>
#include "data/Models.h"
#include "modbus/DeviceEvents.h"
#include "modbus/DeviceModeTracker.h"
#include "modbus/DeviceState.h"
#include "modbus/IModbusClient.h"

// ============================================================
//  Поток одного КАНАЛА связи.
//  Владеет портом (RTU) или соединением (TCP) и опрашивает через
//  него все свои приборы по кругу, переключая адрес.
//  Один порт COM нельзя открыть дважды — поэтому владелец именно канал,
//  а не отдельная печь.
// ============================================================
class ChannelThread : public wxThread {
public:
    ChannelThread(const Connection& connection,
                  const std::vector<Device>& devices,
                  int pollIntervalSec,
                  int readAttempts,
                  wxEvtHandler* sink);
    ~ChannelThread() override;

    // RAII: копирование запрещено
    ChannelThread(const ChannelThread&) = delete;
    ChannelThread& operator=(const ChannelThread&) = delete;

    int connectionId() const { return connection_.id; }
    bool hasDevice(int deviceId) const;

    void postCommand(int deviceId, const DeviceCommand& cmd);
    DeviceState getState(int deviceId) const;
    int connectedDevices() const;

    void requestStop() { stopFlag_ = true; }

protected:
    ExitCode Entry() override;

private:
    // Всё, что относится к одной печи на канале
    struct Worker {
        Device      device;
        DeviceState state;
        mutable std::mutex stateMutex;
        std::mutex         cmdMutex;
        std::queue<DeviceCommand> commands;
        int  prevMode = 0;
        bool firstPoll = true;
        DeviceModeTracker modeTracker;

        // Все три программы прочитаны после подключения. Если прибор
        // не отдаёт неактивные слоты в «Работе», повторять попытку каждый
        // опрос не будем — только при следующем подключении или по команде.
        bool slotsFullAttempted = false;

        // Последний текст ошибки подэтапа опроса (слот) —
        // чтобы не писать одинаковое событие в журнал на каждом цикле.
        std::string lastPollError;

        // Последняя ошибка необязательного чтения 0x000D — чтобы не
        // повторять одинаковую строку в файловом журнале на каждом цикле.
        std::string lastSetpointError;

    };

    std::unique_ptr<IModbusClient> makeClient() const;

    bool ensureConnected();
    bool ensureConnectedWithRetries();
    bool waitBeforeReconnect();
    int  reconnectPauseMs() const;
    bool readHoldingWithRetries(uint16_t address, uint16_t count,
                                std::vector<uint16_t>& out, size_t minCount,
                                const std::string& stage, int deviceId,
                                std::string& error);
    void pollWorker(Worker& w);
    bool processCommands(Worker& w);
    bool readSlot(Worker& w, int slot, std::vector<Step>& out, std::string& error);

    void updateState(Worker& w, const std::function<void(DeviceState&)>& fn);
    void publishState(const Worker& w);
    void publishResult(int deviceId, CommandType type, int slot,
                       int startStep, bool ok, const std::string& msg);
    void publishExternalCommand(int deviceId, DeviceModeChange change,
                                int program);
    void publishError(int deviceId, const wxString& text);
    void markAllDisconnected(const std::string& error);
    void waitInterval();

    Connection                  connection_;
    std::vector<std::unique_ptr<Worker>> workers_;
    int                         pollIntervalSec_;
    int                         readAttempts_;
    wxEvtHandler*               sink_;
    std::unique_ptr<IModbusClient> client_;
    std::atomic<bool>           stopFlag_;
    // После таймаута/обрыва соединение закрыто; перед новым connect
    // выдерживаем паузу, привязанную к timeout_ms.
    bool                        reconnectPausePending_ = false;
};
