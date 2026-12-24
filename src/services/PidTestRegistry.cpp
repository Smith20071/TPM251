#include "services/PidTestRegistry.h"
#include <mutex>

namespace {
std::mutex g_mutex;
int g_active[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
int g_phase[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
} // namespace

void PidTestRegistry::setActive(int deviceId, int testNo, Phase phase) {
    if (deviceId < 1 || deviceId > 8) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_active[deviceId] = testNo > 0 ? testNo : 0;
    g_phase[deviceId] = testNo > 0 ? static_cast<int>(phase) : 0;
}

int PidTestRegistry::activeTestNo(int deviceId) {
    if (deviceId < 1 || deviceId > 8) return 0;
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_active[deviceId];
}

PidTestRegistry::Phase PidTestRegistry::activePhase(int deviceId) {
    if (deviceId < 1 || deviceId > 8) return None;
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_active[deviceId] > 0 ? static_cast<Phase>(g_phase[deviceId]) : None;
}
