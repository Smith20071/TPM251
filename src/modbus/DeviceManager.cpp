#include "modbus/DeviceManager.h"

DeviceManager::DeviceManager() = default;

DeviceManager::~DeviceManager() {
    stopAll();
}

// ============================================================
//  Перенастройка каналов
// ============================================================
void DeviceManager::configure(const std::vector<Connection>& connections,
                              const std::vector<Device>& devices,
                              int pollIntervalSec, int readAttempts) {
    std::lock_guard<std::mutex> lock(mutex_);

    // 1. Остановить всё, что было
    for (auto& ch : channels_) {
        if (ch && ch->IsAlive()) {
            ch->requestStop();
            ch->Wait();
        }
    }
    channels_.clear();

    if (!sink_) return;   // без sink события уходят в никуда

    // 2. Запустить поток на каждый включённый канал, у которого есть печи
    for (const auto& c : connections) {
        if (!c.enable) continue;

        std::vector<Device> own;
        for (const auto& d : devices) {
            if (d.enable && d.connection_id == c.id)
                own.push_back(d);
        }
        if (own.empty()) continue;

        auto channel = std::make_unique<ChannelThread>(
            c, own, pollIntervalSec, readAttempts, sink_);
        channel->Run();
        channels_.push_back(std::move(channel));
    }
}

void DeviceManager::stopAll() {
    std::lock_guard<std::mutex> lock(mutex_);

    for (auto& ch : channels_) {
        if (ch && ch->IsAlive()) ch->requestStop();
    }
    for (auto& ch : channels_) {
        if (ch && ch->IsAlive()) ch->Wait();
    }
    channels_.clear();
}

// ============================================================
//  Команды и состояния
// ============================================================
ChannelThread* DeviceManager::findChannelForDevice(int deviceId) const {
    for (const auto& ch : channels_)
        if (ch && ch->hasDevice(deviceId)) return ch.get();
    return nullptr;
}

void DeviceManager::sendCommand(int deviceId, const DeviceCommand& cmd) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ChannelThread* ch = findChannelForDevice(deviceId))
        ch->postCommand(deviceId, cmd);
}

DeviceState DeviceManager::getState(int deviceId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ChannelThread* ch = findChannelForDevice(deviceId))
        return ch->getState(deviceId);

    // Печь не опрашивается: не включена, без канала или канал выключен
    DeviceState s;
    s.id      = deviceId;
    s.enabled = false;
    // CP1251 -> UTF-8: интерфейс читает error через wxString::FromUTF8
    s.error   = wxString("не опрашивается").utf8_string();
    return s;
}

int DeviceManager::connectedCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    int n = 0;
    for (const auto& ch : channels_)
        if (ch) n += ch->connectedDevices();
    return n;
}
