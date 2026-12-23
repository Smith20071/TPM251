#include "services/PidTestRegistry.h"
#include <mutex>

namespace {
std::mutex g_mutex;
int g_active[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
} // namespace

void PidTestRegistry::setActive(int deviceId, int testNo) {
    if (deviceId < 1 || deviceId > 8) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_active[deviceId] = testNo > 0 ? testNo : 0;
}

int PidTestRegistry::activeTestNo(int deviceId) {
    if (deviceId < 1 || deviceId > 8) return 0;
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_active[deviceId];
}
