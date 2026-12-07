#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "data/Models.h"

// ============================================================
//  Снимок состояния одной печи для UI.
//  Живёт только в памяти (в DeviceManager), в БД не пишется.
// ============================================================
struct DeviceState {
    int         id = 0;              // 1..8
    bool        enabled = false;     // из Device.enable
    bool        connected = false;   // есть ли TCP-связь
    double      temperature = 0.0;   // текущая температура, °C
    double      setpoint = 0.0;      // текущая уставка, °C
    int         program = 0;         // номер программы ТРМ251 (0..3)
    int         step = 0;            // номер шага (1..5, 0 = нет)
    int         mode = 0;            // режим работы прибора
    int         output = 0;          // выходная мощность, 0..1000
    std::string error;               // текст последней ошибки (пусто = нет)
    std::string lastUpdate;          // время последнего успешного опроса

    // Шаги активной программы (читаются при каждом опросе из прибора).
    // Пустой вектор = программа не выбрана или не прочитана.
    std::vector<Step> activeSteps;

    // Проверка «идёт ли процесс» (режим 1 = Работа)
    bool isRunning() const { return mode == 1; }
};

// ============================================================
//  Команда от UI к потоку печи.
// ============================================================
enum class CommandType {
    LoadProgram,   // записать шаги в указанную программу ТРМ251
    Start,         // запустить программу
    Stop,          // остановить программу
    ReadConfig     // прочитать текущую программу из прибора
};

struct DeviceCommand {
    CommandType         type = CommandType::ReadConfig;
    int                 slot = 1;          // номер программы в ТРМ251 (1..3)
    int                 t_scl = 0;         // масштаб времени (0 = мин, 1 = сек)
    std::vector<Step>   steps;             // для LoadProgram (до 5 шагов)
};