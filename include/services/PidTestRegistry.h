#pragma once

// Текст cp1251/UTF-8 не важен: это только целочисленный номер активного
// ПИД-теста по печи. TelemetryLog читает его из потока канала, контроллер
// теста пишет из UI-потока, поэтому доступ защищён мьютексом.
class PidTestRegistry {
public:
    static void setActive(int deviceId, int testNo);
    static int activeTestNo(int deviceId);
};
