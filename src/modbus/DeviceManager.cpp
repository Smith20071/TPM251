#include "modbus/DeviceManager.h"

DeviceManager::DeviceManager() = default;

DeviceManager::~DeviceManager() {
    stopAll();
}

// ============================================================
//  Запуск / остановка потоков
// ============================================================
void DeviceManager::startDevice(const Device& dev, int pollIntervalSec) {
    if (dev.id < 1 || dev.id > 8) return;
    if (!sink_) return;   // без sink события уходят в никуда

    std::lock_guard<std::mutex> lock(mutex_);
    auto& slot = threads_[dev.id - 1];

    // Если поток уже запущен — перезапускаем (новые настройки)
    if (slot && slot->IsAlive()) {
        slot->requestStop();
        slot->Wait();
        slot.reset();
    }

    slot = std::make_unique<DeviceThread>(dev, pollIntervalSec, sink_);
    slot->Run();
}

void DeviceManager::stopDevice(int deviceId) {
    if (deviceId < 1 || deviceId > 8) return;

    std::lock_guard<std::mutex> lock(mutex_);
    auto& slot = threads_[deviceId - 1];
    if (!slot) return;

    if (slot->IsAlive()) {
        slot->requestStop();
        slot->Wait();
    }
    slot.reset();
}

void DeviceManager::restartDevice(const Device& dev, int pollIntervalSec) {
    if (dev.id < 1 || dev.id > 8) return;

    // startDevice сам обработает случай «поток уже был» —
    // остановит старый и запустит новый с актуальным Device.
    startDevice(dev, pollIntervalSec);
}

void DeviceManager::stopAll() {
    std::lock_guard<std::mutex> lock(mutex_);

    // Сначала всем — сигнал stop (быстро, без блокировки)
    for (auto& t : threads_) {
        if (t && t->IsAlive()) {
            t->requestStop();
        }
    }

    // Затем ждём каждого. Это уже последовательно, но поток
    // проверяет stopFlag каждые 100 мс, так что все завершатся
    // примерно одновременно.
    for (auto& t : threads_) {
        if (t && t->IsAlive()) {
            t->Wait();
        }
        t.reset();
    }
}

// ============================================================
//  Команды и состояния
// ============================================================
void DeviceManager::sendCommand(int deviceId, const DeviceCommand& cmd) {
    if (deviceId < 1 || deviceId > 8) return;

    // Копируем указатель под мьютексом — защита от stopDevice в этот момент
    DeviceThread* t = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& slot = threads_[deviceId - 1];
        if (slot && slot->IsAlive()) {
            t = slot.get();
        }
    }
    if (t) {
        // postCommand потокобезопасен, мьютекс менеджера уже не нужен
        t->postCommand(cmd);
    }
}

DeviceState DeviceManager::getState(int deviceId) const {
    if (deviceId < 1 || deviceId > 8) {
        DeviceState empty;
        empty.error = "неверный id";
        return empty;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto& slot = threads_[deviceId - 1];
    if (slot && slot->IsAlive()) {
        return slot->getState();
    }

    // Поток не запущен — возвращаем «нейтральный» снимок
    DeviceState s;
    s.id      = deviceId;
    s.enabled = false;
    s.error   = "не запущено";
    return s;
}

int DeviceManager::connectedCount() const {
    int n = 0;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& t : threads_) {
        if (t && t->IsAlive()) {
            if (t->getState().connected) ++n;
        }
    }
    return n;
}