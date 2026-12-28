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
    double      setpoint = 0.0;      // мгновенная уставка 0x000D не читается (баг ТРМ251)
    bool        has_setpoint = false;
    double      target_setpoint = 0.0; // целевая уставка текущего шага программы, °C
    bool        has_target_setpoint = false;
    int         program = 0;         // номер программы ТРМ251 (0..3)
    int         step = 0;            // номер шага (1..5, 0 = нет)
    int         mode = 0;            // режим работы прибора
    int         output = 0;          // выходная мощность, 0..1000
    std::string error;               // текст последней ошибки (пусто = нет)
    std::string lastUpdate;          // время последнего успешного опроса
    int         pid_test_no = 0;     // номер активного ПИД-теста (0 — обычный опрос)
    int         pid_test_phase = 0;  // 0 — нет, 1 — прогрев, 2 — калибровка ПИД

    // Шаги активной программы (читаются при каждом опросе из прибора).
    // Пустой вектор = программа не выбрана или не прочитана.
    std::vector<Step> activeSteps;

    // Что загружено в прибор: шаги каждой из трёх программ.
    // Читается из прибора, а не из нашей памяти, поэтому верно и тогда,
    // когда программы заливали прямо с ТРМ251.
    // Вектор может содержать все 5 шагов, у неиспользуемых temp == 0.
    std::vector<Step> slotSteps[3];

    // Есть ли шаги в слоте (1..3) — для кнопок «Старт N».
    // Пустые шаги приходят с уставкой 0.
    bool slotLoaded(int slot) const {
        if (slot < 1 || slot > 3) return false;
        for (const auto& s : slotSteps[slot - 1])
            if (s.temp > 0) return true;
        return false;
    }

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
    int                 start_step = 1;    // с какого шага программы пускать (1..5)
    int                 t_scl = 0;         // масштаб времени (0 = мин, 1 = сек)
    std::vector<Step>   steps;             // для LoadProgram (до 5 шагов)
};
