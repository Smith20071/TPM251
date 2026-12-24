#pragma once

// Текст cp1251/UTF-8 не важен: это только целочисленный номер активного
// ПИД-теста по печи. TelemetryLog читает его из потока канала, контроллер
// теста пишет из UI-потока, поэтому доступ защищён мьютексом.
class PidTestRegistry {
public:
    // Фаза активной калибровки для плитки/телеметрии.
    enum Phase { None = 0, Preheating = 1, Calibrating = 2 };
    static void setActive(int deviceId, int testNo, Phase phase = Calibrating);
    static int activeTestNo(int deviceId);
    static Phase activePhase(int deviceId);
};
