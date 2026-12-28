#pragma once
#include <wx/wx.h>
#include <memory>
#include <mutex>
#include <vector>
#include "data/Models.h"
#include "modbus/ChannelThread.h"
#include "modbus/DeviceEvents.h"
#include "modbus/DeviceState.h"

// ============================================================
//  Владелец потоков опроса. Живёт в App, UI общается только с ним.
//
//  Поток — на КАНАЛ связи (COM-порт или TCP-шлюз), потому что один порт
//  нельзя открыть дважды, а на линии RS485 может быть несколько приборов.
//  Печь (прибор) — это адрес на канале.
// ============================================================
class DeviceManager {
public:
    DeviceManager();
    ~DeviceManager();

    // RAII: копирование запрещено
    DeviceManager(const DeviceManager&) = delete;
    DeviceManager& operator=(const DeviceManager&) = delete;

    // Куда слать события (MainFrame)
    void setSink(wxEvtHandler* sink) { sink_ = sink; }

    // Полная перенастройка: остановить все каналы и запустить заново
    // по текущим настройкам интерфейсов и устройств.
    void configure(const std::vector<Connection>& connections,
                   const std::vector<Device>& devices,
                   int pollIntervalSec, int readAttempts = 3);

    // Остановить все каналы (выход из программы)
    void stopAll();

    // Послать команду конкретной печи
    void sendCommand(int deviceId, const DeviceCommand& cmd);

    // Снимок состояния печи
    DeviceState getState(int deviceId) const;

    // Сколько печей сейчас на связи (для статусбара)
    int connectedCount() const;

private:
    // Вызывать под mutex_
    ChannelThread* findChannelForDevice(int deviceId) const;

    std::vector<std::unique_ptr<ChannelThread>> channels_;
    mutable std::mutex mutex_;
    wxEvtHandler* sink_ = nullptr;
};
