#include "modbus/DeviceModeTracker.h"

void DeviceModeTracker::reset() {
    initialized_ = false;
    lastMode_ = 0;
    lastProgram_ = 0;
    pending_ = PendingOwnCommand();
}

DeviceModeChange DeviceModeTracker::observePoll(int mode, int program) {
    if (!initialized_) {
        initialized_ = true;
        lastMode_ = mode;
        lastProgram_ = program;
        return DeviceModeChange::None;
    }

    if (pending_.active) {
        if (mode == pending_.targetMode) {
            // Наша команда дошла до прибора — это не внешнее событие.
            pending_ = PendingOwnCommand();
            lastMode_ = mode;
            lastProgram_ = program;
            return DeviceModeChange::None;
        }

        // Ещё прежний режим или промежуточное состояние (например, сброс
        // «Завершено» перед пуском). Событие не пишем и ждём целевой режим.
        lastMode_ = mode;
        lastProgram_ = program;
        ++pending_.nonTargetPolls;
        if (pending_.nonTargetPolls >= kOwnCommandStaleLimit)
            pending_ = PendingOwnCommand();
        return DeviceModeChange::None;
    }

    const int previous = lastMode_;
    lastMode_ = mode;
    lastProgram_ = program;

    if (previous != 1 && mode == 1)
        return DeviceModeChange::ExternalStart;
    if (previous == 1 && mode == 0)
        return DeviceModeChange::ExternalStop;
    return DeviceModeChange::None;
}

void DeviceModeTracker::noteOwnCommandSucceeded(CommandType type, int slot) {
    // До первого успешного опроса исходный режим ещё неизвестен. Первый
    // же опрос примет состояние прибора за исходное и не создаст события.
    if (!initialized_) return;
    if (type != CommandType::Start && type != CommandType::Stop) return;

    pending_ = PendingOwnCommand();
    pending_.active = true;
    pending_.type = type;
    pending_.targetMode = (type == CommandType::Start) ? 1 : 0;
    pending_.slot = slot;
}
