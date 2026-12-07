#pragma once
#include <wx/wx.h>
#include <array>
#include <memory>
#include <mutex>
#include "data/Models.h"
#include "modbus/DeviceThread.h"
#include "modbus/DeviceState.h"

// ============================================================
//  Владелец потоков всех печей.
//  Живёт в MainFrame (или App), создаётся один раз.
//  UI общается только через этот класс.
// ============================================================
class DeviceManager {
public:
    DeviceManager();
    ~DeviceManager();

    // RAII: копирование запрещено
    DeviceManager(const DeviceManager&) = delete;
    DeviceManager& operator=(const DeviceManager&) = delete;

    // Запустить поток для печи (если ещё не запущен)
    // pollIntervalSec — период опроса из app_settings
    void startDevice(const Device& dev, int pollIntervalSec);

    // Остановить поток печи и дождаться его завершения
    void stopDevice(int deviceId);

    // Перезапустить поток (например, после изменения host/port/addr/enable)
    void restartDevice(const Device& dev, int pollIntervalSec);

    // Остановить все потоки (вызывается в деструкторе и при выходе)
    void stopAll();

    // Послать команду конкретной печи
    void sendCommand(int deviceId, const DeviceCommand& cmd);

    // Получить снимок состояния печи (под мьютексом)
    // Если поток не запущен — вернёт state с id и error="не запущено"
    DeviceState getState(int deviceId) const;

    // Сколько печей сейчас подключено (для статусбара)
    int connectedCount() const;

    // Событийный получатель (MainFrame)
    void setSink(wxEvtHandler* sink) { sink_ = sink; }

private:
    // Индексы 0..7 соответствуют id 1..8
    std::array<std::unique_ptr<DeviceThread>, 8> threads_;
    mutable std::mutex mutex_;   // защищает threads_ при start/stop/restart
    wxEvtHandler* sink_ = nullptr;
};