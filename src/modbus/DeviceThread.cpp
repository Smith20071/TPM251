#include "modbus/DeviceThread.h"
#include "services/TelemetryLog.h" 
#include <wx/event.h>
#include <cstring>
#include <cmath>
#include <functional>

// ============================================================
//  Определения событий (объявлены в .h)
// ============================================================
wxDEFINE_EVENT(EVT_DEVICE_STATE,            wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_COMMAND_RESULT,   wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_PROGRAM_FINISHED, wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_ERROR,            wxThreadEvent);

// ============================================================
//  Коды исключительных ситуаций ТРМ251 (регистр 0x0003)
// ============================================================
namespace {

std::string decodeStatus(uint16_t code) {
    switch (code) {
    case 0x0000: return "";
    case 0xF006: return "данные не готовы";
    case 0xF007: return "датчик отключён";
    case 0xF008: return "высокая температура свободных концов ТП";
    case 0xF009: return "низкая температура свободных концов ТП";
    case 0xF00A: return "измеренное значение слишком велико";
    case 0xF00B: return "измеренное значение слишком мало";
    case 0xF00C: return "короткое замыкание датчика";
    case 0xF00D: return "обрыв датчика";
    case 0xF00E: return "нет связи с АЦП";
    case 0xF00F: return "некорректный калибровочный коэффициент";
    default:
        return "неизвестная ошибка 0x" +
               std::to_string(static_cast<int>(code));
    }
}

std::string nowString() {
    wxDateTime t = wxDateTime::Now();
    return t.Format("%Y-%m-%d %H:%M:%S").ToStdString();
}

} // namespace

// ============================================================
//  Конструктор / деструктор
// ============================================================
DeviceThread::DeviceThread(const Device& device, int pollIntervalSec,
                           wxEvtHandler* sink)
    : wxThread(wxTHREAD_JOINABLE)
    , device_(device)
    , pollIntervalSec_(pollIntervalSec > 0 ? pollIntervalSec : 5)
    , sink_(sink)
    , client_(device.host, device.port, device.addr)
    , stopFlag_(false)
{
    state_.id      = device_.id;
    state_.enabled = device_.enable;
    state_.error   = device_.host.empty() ? "хост не задан" : "";
}

DeviceThread::~DeviceThread() {
    requestStop();
    if (IsAlive()) {
        Wait();
    }
}

// ============================================================
//  Публичный API (вызывается из UI-потока)
// ============================================================
void DeviceThread::postCommand(const DeviceCommand& cmd) {
    std::lock_guard<std::mutex> lock(cmdMutex_);
    commands_.push(cmd);
}

DeviceState DeviceThread::getState() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return state_;
}

void DeviceThread::requestStop() {
    stopFlag_ = true;
}

// ============================================================
//  Внутренние помощники
// ============================================================
void DeviceThread::updateState(const std::function<void(DeviceState&)>& fn) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    fn(state_);
}

void DeviceThread::publishState() {
    DeviceState snapshot;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        snapshot = state_;
    }
    auto* evt = new wxThreadEvent(EVT_DEVICE_STATE);
    evt->SetPayload(snapshot);
    wxQueueEvent(sink_, evt);
}

void DeviceThread::publishCommandResult(const DeviceCommand& cmd, bool ok,
                                        const std::string& msg) {
    CommandResult res;
    res.deviceId = device_.id;
    res.type     = cmd.type;
    res.success  = ok;
    res.message  = msg;
    auto* evt = new wxThreadEvent(EVT_DEVICE_COMMAND_RESULT);
    evt->SetPayload(res);
    wxQueueEvent(sink_, evt);
}

bool DeviceThread::hasCommands() {
    std::lock_guard<std::mutex> lock(cmdMutex_);
    return !commands_.empty();
}

void DeviceThread::waitInterval() {
    const int totalMs = pollIntervalSec_ * 1000;
    const int stepMs  = 100;
    for (int waited = 0; waited < totalMs; waited += stepMs) {
        if (stopFlag_ || TestDestroy()) return;
        if (hasCommands()) return;   // прервать ожидание ради команды
        wxMilliSleep(stepMs);
    }
}

// ============================================================
//  Опрос прибора
// ============================================================
void DeviceThread::pollOnce() {
    if (device_.host.empty()) {
        updateState([](DeviceState& s) {
            s.connected = false;
            s.error = "хост не задан";
        });
        publishState();
        return;
    }

    if (!client_.isConnected()) {
        if (!client_.connect()) {
            std::string err = client_.lastError();
            updateState([&err](DeviceState& s) {
                s.connected = false;
                s.error = "нет связи: " + err;
            });
            publishState();
            return;
        }
    }

    // Читаем блок 0x0003..0x0011 (15 регистров)
    std::vector<uint16_t> regs;
    if (!client_.readHoldingRegisters(0x0003, 15, regs) || regs.size() < 15) {
        std::string err = client_.lastError();
        bool wasConnected = getState().connected;   // <-- ДОБАВИТЬ

        client_.disconnect();
        updateState([&err](DeviceState& s) {
            s.connected = false;
            s.error = "ошибка опроса: " + err;
        });
        publishState();

        if (wasConnected) {                         // <-- ДОБАВИТЬ
            auto* evt = new wxThreadEvent(EVT_DEVICE_ERROR);
            evt->SetInt(device_.id);
            evt->SetString("Потеря связи с печью");
            wxQueueEvent(sink_, evt);
        }
        return;
    }

    uint16_t status = regs[0];
    uint16_t floatHi = regs[1];
    uint16_t floatLo = regs[2];
    uint16_t output  = regs[9];
    uint16_t setpoint= regs[10];
    uint16_t program = regs[12];
    uint16_t step    = regs[13];
    uint16_t mode    = regs[14];

    // Склейка float32 (big-endian word order — как у ТРМ251)
    uint32_t bits = (static_cast<uint32_t>(floatHi) << 16)
                  |  static_cast<uint32_t>(floatLo);
    float temp = 0.0f;
    std::memcpy(&temp, &bits, sizeof(temp));

    // Читаем шаги активной программы (если выбрана)
    std::vector<Step> activeSteps;
    std::string stepErr;
    if (program >= 1 && program <= 3) {
        uint16_t base = (program == 1) ? 0x0101 :
                        (program == 2) ? 0x0115 : 0x0129;
        std::vector<uint16_t> stepRegs;
        if (client_.readHoldingRegisters(base, 20, stepRegs)
                && stepRegs.size() >= 20) {
            for (int i = 0; i < 5; ++i) {
                int idx = i * 4;
                int t = stepRegs[idx];
                if (t <= 0) continue;   // пустой шаг пропускаем
                Step s;
                s.number   = i + 1;
                s.temp     = t;
                s.rate_min = stepRegs[idx + 2];
                s.hold_min = stepRegs[idx + 3];
                activeSteps.push_back(s);
            }
        } else {
            stepErr = "шаги не прочитаны: " + client_.lastError();
        }
    }

    std::string errText = decodeStatus(status);
    if (!stepErr.empty()) {
        if (!errText.empty()) errText += "; ";
        errText += stepErr;
    }
    std::string nowStr  = nowString();

    // Обнаружение завершения программы:
    // был режим «Работа» (1), стал «Стоп» (0) или «Завершено» (3)
    bool justFinished = (prevMode_ == 1 && (mode == 0 || mode == 3));
    bool justAlarmed = (prevMode_ != 2 && mode == 2);
    prevMode_ = mode;

    updateState([&](DeviceState& s) {
        s.connected   = true;
        s.temperature = temp;
        s.setpoint    = static_cast<double>(setpoint);
        s.output      = output;
        s.program     = program;
        s.step        = step;
        s.mode        = mode;
        s.error       = errText;
        s.lastUpdate  = nowStr;
        s.activeSteps = activeSteps;
    });
    publishState();

    // Запись точки в телеметрию
    TelemetryLog::write(getState());

    // Если программа только что завершилась — послать событие в UI
    if (justFinished) {
        auto* evt = new wxThreadEvent(EVT_DEVICE_PROGRAM_FINISHED);
        evt->SetInt(device_.id);
        wxQueueEvent(sink_, evt);
    }

    if (justAlarmed) {
        auto* evt = new wxThreadEvent(EVT_DEVICE_ERROR);
        evt->SetInt(device_.id);
        evt->SetString("Авария печи");
        wxQueueEvent(sink_, evt);
    }
}

// ============================================================
//  Обработка одной команды из очереди
// ============================================================
bool DeviceThread::processOneCommand() {
    DeviceCommand cmd;
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        if (commands_.empty()) return false;
        cmd = commands_.front();
        commands_.pop();
    }

    bool ok = false;
    std::string msg;

    if (!client_.isConnected()) {
        if (!client_.connect()) {
            publishCommandResult(cmd, false,
                "нет связи: " + client_.lastError());
            return true;
        }
    }

    switch (cmd.type) {

    // -------- LoadProgram --------
    case CommandType::LoadProgram: {
        do {
            // 1. Прибор должен быть в Стоп
            std::vector<uint16_t> m;
            if (!client_.readHoldingRegisters(0x0011, 1, m)) {
                msg = "не удалось прочитать режим: " + client_.lastError();
                break;
            }
            if (m[0] != 0) {
                msg = "прибор не в режиме Стоп, загрузка невозможна";
                break;
            }

            // 2. Проверка слота
            if (cmd.slot < 1 || cmd.slot > 3) {
                msg = "неверный номер программы (должен быть 1..3)";
                break;
            }

            // 3. Валидация шагов
            for (const auto& s : cmd.steps) {
                if (s.temp < 0 || s.temp > 1260) {
                    msg = "температура вне диапазона (0..1260)";
                    break;
                }
                if (s.rate_min < 0 || s.rate_min > 1092) {
                    msg = "время роста вне диапазона (0..1092)";
                    break;
                }
                if (s.hold_min < 0 || s.hold_min > 1092) {
                    msg = "время выдержки вне диапазона (0..1092)";
                    break;
                }
            }
            if (!msg.empty()) break;

            // 4. Собрать 20 регистров (5 шагов × 4)
            std::vector<uint16_t> stepRegs;
            stepRegs.reserve(20);
            for (int i = 0; i < 5; ++i) {
                uint16_t t = 0, r = 0, h = 0;
                if (i < static_cast<int>(cmd.steps.size())) {
                    t = static_cast<uint16_t>(cmd.steps[i].temp);
                    r = static_cast<uint16_t>(cmd.steps[i].rate_min);
                    h = static_cast<uint16_t>(cmd.steps[i].hold_min);
                }
                stepRegs.push_back(t);   // уставка
                stepRegs.push_back(0);   // dot = 0 (целые градусы)
                stepRegs.push_back(r);   // время роста
                stepRegs.push_back(h);   // время выдержки
            }

            // 5. Записать t.SCL (0x0100)
            if (!client_.writeHoldingRegisters(0x0100,
                    { static_cast<uint16_t>(cmd.t_scl) })) {
                msg = "ошибка записи t.SCL: " + client_.lastError();
                break;
            }

            // 6. Записать шаги в нужный слот
            uint16_t base = (cmd.slot == 1) ? 0x0101 :
                            (cmd.slot == 2) ? 0x0115 : 0x0129;
            if (!client_.writeHoldingRegisters(base, stepRegs)) {
                msg = "ошибка записи шагов: " + client_.lastError();
                break;
            }

            // 7. Записать номер программы в 0x000F
            if (!client_.writeHoldingRegisters(0x000F,
                    { static_cast<uint16_t>(cmd.slot) })) {
                msg = "ошибка записи номера программы: " + client_.lastError();
                break;
            }

            updateState([&](DeviceState& s) {
                s.program     = cmd.slot;
                s.activeSteps = cmd.steps;
            });
            ok  = true;
            msg = "программа загружена в слот " + std::to_string(cmd.slot);
        } while (false);
        break;
    }

    // -------- Start --------
    case CommandType::Start: {
        do {
            std::vector<uint16_t> m;
            if (!client_.readHoldingRegisters(0x0011, 1, m)) {
                msg = "не удалось прочитать режим: " + client_.lastError();
                break;
            }
            if (m[0] != 0) {
                msg = "прибор не в режиме Стоп, запуск невозможен";
                break;
            }

            if (!client_.writeSingleCoil(0x0050, true)) {
                msg = "ошибка запуска: " + client_.lastError();
                break;
            }

            updateState([](DeviceState& s) { s.mode = 1; });
            ok  = true;
            msg = "программа запущена";
        } while (false);
        break;
    }

    // -------- Stop --------
    case CommandType::Stop: {
        if (!client_.writeSingleCoil(0x0050, false)) {
            msg = "ошибка останова: " + client_.lastError();
            break;
        }
        updateState([](DeviceState& s) { s.mode = 0; });
        ok  = true;
        msg = "программа остановлена";
        break;
    }

    // -------- ReadConfig (пока заглушка) --------
    case CommandType::ReadConfig: {
        msg = "чтение конфигурации пока не реализовано";
        break;
    }

    } // switch

    publishCommandResult(cmd, ok, msg);
    publishState();
    return true;
}

// ============================================================
//  Главный цикл потока
// ============================================================
wxThread::ExitCode DeviceThread::Entry() {
    // Если печь выключена или хост пустой — просто ждём stop
    if (!device_.enable || device_.host.empty()) {
        while (!stopFlag_ && !TestDestroy()) {
            wxMilliSleep(500);
        }
        return static_cast<ExitCode>(0);
    }

    bool firstPoll = true;

    while (!stopFlag_ && !TestDestroy()) {
        // 1. Разобрать все накопившиеся команды
        while (hasCommands()) {
            if (stopFlag_ || TestDestroy()) break;
            if (!processOneCommand()) break;
        }

        // 2. Опросить прибор
        if (stopFlag_ || TestDestroy()) break;
        pollOnce();

        // 3. После первого опроса запоминаем текущий режим,
        //    чтобы не сработало ложное «завершение», если печь
        //    уже стояла к моменту подключения.
        if (firstPoll) {
            firstPoll = false;
            prevMode_ = getState().mode;
        }

        // 4. Подождать интервал
        waitInterval();
    }

    client_.disconnect();
    return static_cast<ExitCode>(0);
}