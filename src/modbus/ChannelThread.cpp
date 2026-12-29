#include "modbus/ChannelThread.h"
#include "services/TelemetryLog.h"
#include "services/PidTestRegistry.h"
#include "services/EventLog.h"
#include "utils/Logger.h"
#include "modbus/ModbusRtuClient.h"
#include "modbus/ModbusTcpClient.h"
#include "modbus/ModbusHex.h"
#include <wx/event.h>
#include <wx/datetime.h>
#include <algorithm>
#include <cmath>
#include <cstring>

// Определения событий (объявлены в DeviceEvents.h)
wxDEFINE_EVENT(EVT_DEVICE_STATE,            wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_COMMAND_RESULT,   wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_PROGRAM_FINISHED, wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_ERROR,            wxThreadEvent);
wxDEFINE_EVENT(EVT_DEVICE_EXTERNAL_COMMAND, wxThreadEvent);

namespace {

// Коды исключительных ситуаций ТРМ251 (регистр 0x0003)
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
        return "неизвестная ошибка " + modbus_text::hexWord(code);
    }
}

std::string nowString() {
    wxDateTime t = wxDateTime::Now();
    return t.Format("%Y-%m-%d %H:%M:%S").ToStdString();
}

uint16_t slotBase(int slot) {
    return (slot == 1) ? 0x0101 : (slot == 2) ? 0x0115 : 0x0129;
}

// Пауза между последовательными Modbus-запросами внутри одного цикла опроса.
// Нужна, чтобы шлюз/прибор успевали обработать предыдущий кадр.
constexpr int kInterRequestPauseMs = 100;

// Тексты в exe — CP1251, а DeviceState::error в интерфейсе читается как UTF-8
// (wxString::FromUTF8). Без перекодировки ошибка на плитке не показывалась.
std::string asUtf8(const std::string& cp1251) {
    return wxString(cp1251.c_str()).utf8_string();
}

// Выход из состояния «Программа технолога завершена» (режим 3).
// ТРМ251 отвергает в этом режиме команду останова 0x0050=0x0000
// (Modbus exception 0x11). Но команда пуска из «Завершено» работает:
// прибор начинает выполнять программу, после чего штатная команда
// останова переводит его в «Стоп». Делаем это сразу, не давая печи
// отработать сколько-нибудь заметное время. Затем можно выбрать
// программу и шаг (они пишутся только в «Стоп»).
bool resetCompletedProgram(IModbusClient& client, std::string& error) {
    error.clear();

    // Одна попытка «пуск → дождаться Работа → стоп → дождаться Стоп».
    // leftCompleted=true означает, что прибор вышел из «Завершено» хотя бы
    // на мгновение (дальше ошибка уже не про пуск, а про останов).
    auto tryPulse = [&](bool& leftCompleted, std::string& why) -> bool {
        leftCompleted = false;
        why.clear();
        if (!client.writeSingleCoil(0x0050, true)) {
            why = "не удалось выйти из режима «Завершено»: " + client.lastError();
            return false;
        }

        for (int attempt = 0; attempt < 20; ++attempt) {
            wxMilliSleep(100);
            std::vector<uint16_t> st;
            if (!client.readHoldingRegisters(0x000F, 3, st) || st.size() < 3)
                continue;
            const int mode = st[2];
            if (mode == 1) { leftCompleted = true; break; }
            if (mode == 0) return true;   // некоторые прошивки сбрасывают сразу
            if (mode != 3) { leftCompleted = true; break; }
        }
        if (!leftCompleted) {
            why = "прибор не вышел из режима «Завершено» после команды пуска";
            return false;
        }

        if (!client.writeSingleCoil(0x0050, false)) {
            why = "прибор вышел из «Завершено», но не удалось его остановить: " +
                  client.lastError();
            return false;
        }

        for (int attempt = 0; attempt < 30; ++attempt) {
            wxMilliSleep(100);
            std::vector<uint16_t> st;
            if (!client.readHoldingRegisters(0x000F, 3, st) || st.size() < 3)
                continue;
            if (st[2] == 0) return true;
        }
        why = "прибор не перешёл в «Стоп» после сброса «Завершено»";
        return false;
    };

    bool leftCompleted = false;
    std::string why;
    if (tryPulse(leftCompleted, why))
        return true;
    if (leftCompleted) {
        // Устройство вышло из «Завершено», но не остановилось — повторять
        // пуск опасно, возвращаем исходную ошибку.
        error = why;
        return false;
    }

    // Частный случай, наблюдавшийся на реальном ТРМ251: после одношаговой
    // программы в «Завершено» прибор помнит текущим шаг 5, а он пуст.
    // Команда пуска тогда не переводит прибор в «Работа». Временно задаём
    // шаг 5 непустым (уставка 1 °C — ниже температуры остывающей печи,
    // выход не включится), снова делаем пуск-стоп и восстанавливаем шаг 5.
    {
        std::vector<uint16_t> m;
        if (!client.readHoldingRegisters(0x0011, 1, m) || m.empty() || m[0] != 3) {
            error = why;
            return false;
        }
        std::vector<uint16_t> pr;
        if (!client.readHoldingRegisters(0x000F, 1, pr) || pr.empty() ||
            pr[0] < 1 || pr[0] > 3) {
            error = why + "; не удалось прочитать текущую программу для выхода из «Завершено»";
            return false;
        }
        const uint16_t step5Base = static_cast<uint16_t>(slotBase(pr[0]) + 16);
        std::vector<uint16_t> original;
        if (!client.readHoldingRegisters(step5Base, 4, original) || original.size() < 4) {
            error = why + "; не удалось прочитать шаг 5 текущей программы: " + client.lastError();
            return false;
        }
        // Выдержка 5 мин, чтобы прибор не успел завершить этот шаг до
        // команды «Стоп» (уставка 1 °C ниже температуры печи — нагрев не идёт).
        if (!client.writeHoldingRegisters(step5Base, { 1, 0, 0, 5 })) {
            error = why + "; не удалось временно задать шаг 5 текущей программы: " + client.lastError();
            return false;
        }

        bool left2 = false;
        std::string why2;
        const bool ok2 = tryPulse(left2, why2);
        // Восстанавливаем исходный шаг 5 (после успешного пуск-стопа прибор уже
        // в «Стоп»; при неудаче — насколько позволит текущий режим).
        const bool restored = client.writeHoldingRegisters(step5Base, original);
        if (!restored) {
            error = (why2.empty() ? why : why2) +
                    "; не удалось восстановить шаг 5 текущей программы: " + client.lastError();
            return false;
        }
        if (ok2) return true;
        error = why2;
        return false;
    }
}

} // namespace

// ============================================================
//  Конструктор / деструктор
// ============================================================
ChannelThread::ChannelThread(const Connection& connection,
                             const std::vector<Device>& devices,
                             int pollIntervalSec,
                             int readAttempts,
                             wxEvtHandler* sink)
    : wxThread(wxTHREAD_JOINABLE)
    , connection_(connection)
    , pollIntervalSec_(pollIntervalSec > 0 ? pollIntervalSec : 5)
    , readAttempts_(readAttempts >= 1 && readAttempts <= 5 ? readAttempts : 3)
    , sink_(sink)
    , stopFlag_(false)
{
    for (const auto& d : devices) {
        auto w = std::make_unique<Worker>();
        w->device = d;
        w->state.id      = d.id;
        w->state.enabled = d.enable;
        workers_.push_back(std::move(w));
    }
}

ChannelThread::~ChannelThread() {
    requestStop();
    if (IsAlive()) Wait();
}

// ============================================================
//  Публичный API (из UI-потока)
// ============================================================
bool ChannelThread::hasDevice(int deviceId) const {
    for (const auto& w : workers_)
        if (w->device.id == deviceId) return true;
    return false;
}

void ChannelThread::postCommand(int deviceId, const DeviceCommand& cmd) {
    for (auto& w : workers_) {
        if (w->device.id != deviceId) continue;
        std::lock_guard<std::mutex> lock(w->cmdMutex);
        w->commands.push(cmd);
        return;
    }
}

DeviceState ChannelThread::getState(int deviceId) const {
    for (const auto& w : workers_) {
        if (w->device.id != deviceId) continue;
        std::lock_guard<std::mutex> lock(w->stateMutex);
        return w->state;
    }
    return DeviceState();
}

int ChannelThread::connectedDevices() const {
    int n = 0;
    for (const auto& w : workers_) {
        std::lock_guard<std::mutex> lock(w->stateMutex);
        if (w->state.connected) ++n;
    }
    return n;
}

// ============================================================
//  Внутренние помощники
// ============================================================
std::unique_ptr<IModbusClient> ChannelThread::makeClient() const {
    const int unit = workers_.empty() ? 16 : workers_.front()->device.addr;
    const int timeout = connection_.timeout_ms > 0 ? connection_.timeout_ms : 1000;

    if (connection_.kind == 1) {
        ModbusRtuClient::Parity parity = ModbusRtuClient::Parity::None;
        if (connection_.parity == 1) parity = ModbusRtuClient::Parity::Even;
        else if (connection_.parity == 2) parity = ModbusRtuClient::Parity::Odd;

        return std::make_unique<ModbusRtuClient>(
            connection_.com_port,
            connection_.baud > 0 ? connection_.baud : 9600,
            unit, timeout, parity);
    }

    return std::make_unique<ModbusTcpClient>(
        connection_.host,
        connection_.port > 0 ? connection_.port : 502,
        unit, timeout);
}

bool ChannelThread::ensureConnected() {
    if (!client_) client_ = makeClient();
    if (!client_) return false;
    if (client_->isConnected()) return true;
    if (reconnectPausePending_) {
        const bool waited = waitBeforeReconnect();
        reconnectPausePending_ = false;
        if (!waited) return false;
    }
    return client_->connect();
}

// Подключение перед очередным циклом опроса. Это не повтор записи команд:
// команды по-прежнему выполняются один раз, а здесь только устанавливается
// соединение, без которого чтение невозможно.
bool ChannelThread::ensureConnectedWithRetries() {
    for (int attempt = 1; attempt <= readAttempts_; ++attempt) {
        if (stopFlag_ || TestDestroy()) return false;
        if (ensureConnected()) {
            if (attempt > 1) {
                Logger::info(wxString::Format(
                    "Канал '%s': подключение восстановлено с попытки %d/%d",
                    wxString::FromUTF8(asUtf8(connection_.name)),
                    attempt, readAttempts_));
            }
            return true;
        }
        reconnectPausePending_ = true;
        if (stopFlag_ || TestDestroy()) return false;
        const std::string err = client_
            ? client_->lastError()
            : std::string("клиент не создан");
        Logger::info(wxString::Format(
            "Канал '%s': ошибка подключения, попытка %d/%d: %s",
            wxString::FromUTF8(asUtf8(connection_.name)),
            attempt, readAttempts_,
            wxString::FromUTF8(asUtf8(err))));
    }
    return false;
}

int ChannelThread::reconnectPauseMs() const {
    const int timeoutMs = connection_.timeout_ms > 0
                              ? connection_.timeout_ms : 1000;
    const int extra = std::min(1000, std::max(250, timeoutMs / 2));
    return timeoutMs + extra;
}

bool ChannelThread::waitBeforeReconnect() {
    const int pauseMs = reconnectPauseMs();
    Logger::info(wxString::Format(
        "Канал '%s': пауза %d мс перед переподключением",
        wxString::FromUTF8(asUtf8(connection_.name)), pauseMs));
    for (int waited = 0; waited < pauseMs; waited += 100) {
        if (stopFlag_ || TestDestroy()) return false;
        wxMilliSleep(std::min(100, pauseMs - waited));
    }
    return true;
}

void ChannelThread::updateState(Worker& w,
                                const std::function<void(DeviceState&)>& fn) {
    std::lock_guard<std::mutex> lock(w.stateMutex);
    fn(w.state);
}

void ChannelThread::publishState(const Worker& w) {
    if (!sink_) return;
    DeviceState snapshot;
    {
        std::lock_guard<std::mutex> lock(w.stateMutex);
        snapshot = w.state;
    }
    auto* evt = new wxThreadEvent(EVT_DEVICE_STATE);
    evt->SetPayload(snapshot);
    wxQueueEvent(sink_, evt);
}

void ChannelThread::publishResult(int deviceId, CommandType type, int slot,
                                  int startStep, bool ok,
                                  const std::string& msg) {
    if (!sink_) return;
    CommandResult res;
    res.deviceId = deviceId;
    res.type     = type;
    res.slot     = slot;
    res.startStep = startStep;
    res.success  = ok;
    // Поток канала формирует строки в CP1251, а UI читает payload через
    // wxString::FromUTF8. Без перекодировки русский текст ошибок/статуса
    // превращался в мусор.
    res.message  = asUtf8(msg);
    auto* evt = new wxThreadEvent(EVT_DEVICE_COMMAND_RESULT);
    evt->SetPayload(res);
    wxQueueEvent(sink_, evt);
}

void ChannelThread::publishExternalCommand(int deviceId,
                                            DeviceModeChange change,
                                            int program) {
    if (!sink_) return;
    if (change != DeviceModeChange::ExternalStart &&
        change != DeviceModeChange::ExternalStop)
        return;

    ExternalCommandInfo info;
    info.deviceId = deviceId;
    info.type = (change == DeviceModeChange::ExternalStart)
                    ? CommandType::Start
                    : CommandType::Stop;
    info.program = program;
    auto* evt = new wxThreadEvent(EVT_DEVICE_EXTERNAL_COMMAND);
    evt->SetPayload(info);
    wxQueueEvent(sink_, evt);
}

void ChannelThread::publishError(int deviceId, const wxString& text) {
    if (!sink_) return;
    auto* evt = new wxThreadEvent(EVT_DEVICE_ERROR);
    evt->SetInt(deviceId);
    evt->SetString(text);
    wxQueueEvent(sink_, evt);
}

void ChannelThread::markAllDisconnected(const std::string& error) {
    for (auto& w : workers_) {
        // После переподключения программы читаем заново
        w->slotsFullAttempted = false;
        const std::string utf8 = asUtf8(error);
        updateState(*w, [&utf8](DeviceState& s) {
            s.connected = false;
            s.error = utf8;
        });
        publishState(*w);
    }
}

void ChannelThread::waitInterval() {
    // Есть команда в очереди — не спим полный интервал: иначе «Старт»,
    // «Стоп» и «Прочитать из печи» выполняются только через несколько
    // секунд, и интерфейс кажется зависшим
    for (const auto& w : workers_) {
        std::lock_guard<std::mutex> lock(w->cmdMutex);
        if (!w->commands.empty()) {
            wxMilliSleep(100);
            return;
        }
    }

    // После таймаута/обрыва пауза выполняется в ensureConnected()
    // непосредственно перед новым connect(); здесь её не дублируем.
    if (reconnectPausePending_) return;

    // Пока хоть одна печь не на связи — пробуем чаще: идёт восстановление
    int effectiveSec = pollIntervalSec_;
    for (const auto& w : workers_) {
        std::lock_guard<std::mutex> lock(w->stateMutex);
        if (!w->state.connected) {
            effectiveSec = std::min(pollIntervalSec_, 2);
            break;
        }
    }

    const int totalMs = effectiveSec * 1000;
    const int stepMs  = 100;
    for (int waited = 0; waited < totalMs; waited += stepMs) {
        if (stopFlag_ || TestDestroy()) return;

        // Прервать ожидание, если у любого прибора появилась команда
        for (auto& w : workers_) {
            std::lock_guard<std::mutex> lock(w->cmdMutex);
            if (!w->commands.empty()) return;
        }
        wxMilliSleep(stepMs);
    }
}

// ============================================================
//  Опрос одного прибора
// ============================================================
bool ChannelThread::readHoldingWithRetries(uint16_t address, uint16_t count,
                                           std::vector<uint16_t>& out,
                                           size_t minCount,
                                           const std::string& stage, int deviceId,
                                           std::string& error) {
    error.clear();
    out.clear();
    std::string lastFailure;
    for (int attempt = 1; attempt <= readAttempts_; ++attempt) {
        if (stopFlag_ || TestDestroy()) {
            error = "остановлено";
            return false;
        }
        if (!ensureConnected()) {
            lastFailure = client_ ? client_->lastError()
                                  : std::string("клиент не создан");
            if (lastFailure.empty()) lastFailure = "не удалось подключиться";
            reconnectPausePending_ = true;
            if (stopFlag_ || TestDestroy()) return false;
            Logger::info(wxString::Format(
                "Канал '%s', устройство %d: ошибка чтения [%s], попытка %d/%d: %s",
                wxString::FromUTF8(asUtf8(connection_.name)), deviceId,
                wxString::FromUTF8(asUtf8(stage)), attempt, readAttempts_,
                wxString::FromUTF8(asUtf8(lastFailure))));
            continue;
        }

        out.clear();
        const bool ok = client_->readHoldingRegisters(address, count, out) &&
                        out.size() >= minCount;
        if (ok) {
            if (attempt > 1) {
                Logger::info(wxString::Format(
                    "Канал '%s', устройство %d: чтение [%s] успешно с попытки %d/%d",
                    wxString::FromUTF8(asUtf8(connection_.name)), deviceId,
                    wxString::FromUTF8(asUtf8(stage)),
                    attempt, readAttempts_));
            }
            error.clear();
            return true;
        }

        lastFailure = client_->lastError();
        if (lastFailure.empty()) lastFailure = "неполный ответ";
        // Закрываем соединение/порт после любой неудачной попытки чтения:
        // для TCP это исключает приём запоздавшего ответа, для RTU —
        // очищает буфер при повторном открытии порта.
        client_->disconnect();
        reconnectPausePending_ = true;
        Logger::info(wxString::Format(
            "Канал '%s', устройство %d: ошибка чтения [%s], попытка %d/%d: %s",
            wxString::FromUTF8(asUtf8(connection_.name)), deviceId,
            wxString::FromUTF8(asUtf8(stage)), attempt, readAttempts_,
            wxString::FromUTF8(asUtf8(lastFailure))));
    }
    error = lastFailure;
    return false;
}

bool ChannelThread::readSlot(Worker& w, int slot, std::vector<Step>& out,
                             std::string& error) {
    out.clear();
    std::vector<uint16_t> regs;
    if (!readHoldingWithRetries(slotBase(slot), 20, regs, 20,
                                "слот " + std::to_string(slot),
                                w.device.id, error))
        return false;

    // Возвращаем все 5 шагов: неиспользуемые — с temp = 0. Так плитка может
    // показать «5 клеток», сразу видно, сколько шагов реально задано.
    for (int i = 0; i < 5; ++i) {
        const int idx = i * 4;
        Step s;
        s.number   = i + 1;
        s.temp     = regs[idx];
        s.rate_min = regs[idx + 2];
        s.hold_min = regs[idx + 3];
        out.push_back(s);
    }
    return true;
}

void ChannelThread::pollWorker(Worker& w) {
    client_->setUnitId(w.device.addr);

    // В «Стоп» ТРМ251 не отдаёт 0x000D (мгновенную уставку) — её там нет.
    // Поэтому обязательные данные читаем двумя блоками без него:
    // 0x0003..0x000C (статус, температура, мощность) и
    // 0x000F..0x0011 (программа, шаг, режим).
    // Регистр 0x000E (состояние устройства сигнализации) не читается: он
    // нигде не используется, аварию определяем по режиму 2 из 0x0011.
    // Регистр 0x000D читаем только после подтверждения mode==1 («Работа»):
    // в «Стоп»/«Завершено» мгновенной уставки нет. Это необязательное
    // значение: ошибка его чтения не считается потерей связи и не пишется
    // в журнал событий.
    std::vector<uint16_t> regs;
    std::vector<uint16_t> stateRegs;
    std::string failStage;
    std::string readError;
    if (!readHoldingWithRetries(0x0003, 10, regs, 10, "0x0003",
                                w.device.id, readError)) {
        failStage = "0x0003";
    } else {
        wxMilliSleep(kInterRequestPauseMs);
        if (!readHoldingWithRetries(0x000F, 3, stateRegs, 3, "0x000F",
                                    w.device.id, readError)) {
            failStage = "0x000F";
        }
    }
    if (!failStage.empty()) {
        if (stopFlag_ || TestDestroy()) return;
        std::string err = readError;
        if (err.empty()) err = "неполный ответ";

        client_->disconnect();
        reconnectPausePending_ = true;
        const std::string utf8Err = asUtf8(
            "ошибка опроса [" + failStage + "]: " + err +
            " (попыток: " + std::to_string(readAttempts_) + ")");
        updateState(w, [&utf8Err](DeviceState& s) {
            s.connected = false;
            s.error = utf8Err;
        });
        publishState(w);

        return;
    }

    const uint16_t status   = regs[0];
    const uint16_t floatHi  = regs[1];
    const uint16_t floatLo  = regs[2];
    const uint16_t output   = regs[9];
    const uint16_t program  = stateRegs[0];
    const uint16_t step     = stateRegs[1];
    const uint16_t mode     = stateRegs[2];

    // Мгновенная уставка (0x000D) существует только в режиме «Работа».
    // Читаем её одним запросом; при ошибке оставляем «Мгнв.: —», не меняя
    // состояние связи и не создавая событие журнала.
    uint16_t setpointRaw = 0;
    bool hasSetpoint = false;
    if (mode == 1) {
        wxMilliSleep(kInterRequestPauseMs);
        std::vector<uint16_t> spRegs;
        if (client_->readHoldingRegisters(0x000D, 1, spRegs) && spRegs.size() >= 1) {
            setpointRaw = spRegs[0];
            hasSetpoint = true;
            if (!w.lastSetpointError.empty()) {
                Logger::info(wxString::Format(
                    "Канал '%s', устройство %d: необязательное чтение [0x000D] восстановилось",
                    wxString::FromUTF8(asUtf8(connection_.name)), w.device.id));
                w.lastSetpointError.clear();
            }
        } else {
            std::string spErr = client_->lastError();
            if (spErr.empty()) spErr = "неполный ответ";
            if (!client_->isConnected()) reconnectPausePending_ = true;
            if (spErr != w.lastSetpointError) {
                Logger::info(wxString::Format(
                    "Канал '%s', устройство %d: необязательное чтение [0x000D] в режиме Работа не удалось: %s",
                    wxString::FromUTF8(asUtf8(connection_.name)), w.device.id,
                    wxString::FromUTF8(asUtf8(spErr))));
                w.lastSetpointError = spErr;
            }
        }
    } else {
        w.lastSetpointError.clear();
    }

    const uint32_t bits = (static_cast<uint32_t>(floatHi) << 16)
                        |  static_cast<uint32_t>(floatLo);
    float temp = 0.0f;
    std::memcpy(&temp, &bits, sizeof(temp));

    // ---- Что загружено в прибор ----
    // В «Стоп» и «Программа завершена» читаем все три программы (оператор
    // должен видеть, что готово к запуску), в «Работе» — только активную,
    // чтобы не грузить линию.
    const bool idle = (mode == 0 || mode == 3);

    // При подключении читаем все три программы, даже если печь уже в работе:
    // иначе на плитке виден только активный слот, а «сколько загружено
    // в остальные» неизвестно. Если прибор не отдаёт неактивные слоты во
    // время работы, попытка одна — повтор только при переподключении или
    // по команде «Прочитать».
    const bool readAll = idle || !w.slotsFullAttempted;

    std::vector<Step> slots[3];
    bool slotsRead[3] = { false, false, false };
    std::string slotErrors[3];
    std::string slotErr;

    if (readAll) {
        for (int k = 0; k < 3; ++k) {
            wxMilliSleep(kInterRequestPauseMs);
            slotsRead[k] = readSlot(w, k + 1, slots[k], slotErrors[k]);
            if (stopFlag_ || TestDestroy()) return;
        }
        w.slotsFullAttempted = true;
    } else if (program >= 1 && program <= 3) {
        wxMilliSleep(kInterRequestPauseMs);
        slotsRead[program - 1] = readSlot(w, program, slots[program - 1],
                                          slotErrors[program - 1]);
        if (stopFlag_ || TestDestroy()) return;
    }
    for (int k = 0; k < 3; ++k) {
        if (!slotsRead[k] && (idle || static_cast<int>(program) == k + 1)) {
            const std::string err = slotErrors[k].empty()
                                       ? std::string("неполный ответ")
                                       : slotErrors[k];
            slotErr = "слот " + std::to_string(k + 1) + ": " +
                      err + " (попыток: " +
                      std::to_string(readAttempts_) + ")";
            break;
        }
    }

    std::string subErr = slotErr;
    if (subErr != w.lastPollError) {
        if (!subErr.empty()) {
            EventLog::writeWithoutOperator(EventType::PollError,
                wxString::FromUTF8(asUtf8(subErr)), w.device.id);
        }
        w.lastPollError = subErr;
    }

    std::string errText = decodeStatus(status);
    if (!subErr.empty()) {
        if (!errText.empty()) errText += "; ";
        errText += subErr;
    }

    const std::string nowStr = nowString();
    // Завершение программы — это только переход в режим 3 («программа
    // технолога завершена»), который прибор выставляет сам.
    // Переход «Работа -> Стоп» (0) — это остановка: кнопкой на панели прибора
    // или нашей командой Stop. Тревогу по нему не поднимаем, иначе оператор
    // получает ложное «программа завершена» каждый раз, когда жмёт Стоп.
    const bool justFinished = (w.prevMode == 1 && mode == 3);
    const bool justAlarmed  = (w.prevMode != 2 && mode == 2);
    w.prevMode = mode;
    const DeviceModeChange externalChange = w.modeTracker.observePoll(mode, program);

    updateState(w, [&](DeviceState& s) {
        s.connected   = true;
        s.temperature = temp;
        // Регистр мгновенной уставки — в десятых долях градуса: 8967 = 896.7 °C.
        // В «Стоп» он недоступен; тогда значение недействительно (has_setpoint=false).
        s.has_setpoint = hasSetpoint;
        s.setpoint    = hasSetpoint ? setpointRaw / 10.0 : 0.0;
        s.output      = output;
        s.program     = program;
        s.step        = step;
        s.mode        = mode;
        s.error       = asUtf8(errText);
        s.lastUpdate  = nowStr;

        for (int k = 0; k < 3; ++k)
            if (slotsRead[k]) s.slotSteps[k] = slots[k];

        s.has_target_setpoint = false;
        s.target_setpoint = 0.0;
        if (program >= 1 && program <= 3) {
            s.activeSteps = s.slotSteps[program - 1];
            const int idx = static_cast<int>(step) - 1;
            // Целевая уставка — только у выполняемого шага в режиме «Работа».
            // В «Стоп»/«Завершено» прибор помнит последний шаг, но его уставка
            // уже не является заданием: на графике это вводило в заблуждение.
            if (mode == 1 && slotsRead[program - 1] && idx >= 0 &&
                idx < static_cast<int>(s.activeSteps.size())) {
                const int target = s.activeSteps[idx].temp;
                if (target > 0) {
                    s.target_setpoint = target;
                    s.has_target_setpoint = true;
                }
            }
        } else {
            s.activeSteps.clear();
        }
    });
    publishState(w);

    DeviceState telemetryState = getState(w.device.id);
    telemetryState.pid_test_no = PidTestRegistry::activeTestNo(w.device.id);
    telemetryState.mode = mode;
    TelemetryLog::write(telemetryState);

    if (w.firstPoll) {
        w.firstPoll = false;
        std::lock_guard<std::mutex> lock(w.stateMutex);
        w.prevMode = w.state.mode;
    }

    if (justFinished) {
        if (sink_) {
            auto* evt = new wxThreadEvent(EVT_DEVICE_PROGRAM_FINISHED);
            evt->SetInt(w.device.id);
            wxQueueEvent(sink_, evt);
        }
    }
    if (justAlarmed) publishError(w.device.id, "Авария устройства");
    publishExternalCommand(w.device.id, externalChange, program);
}

// ============================================================
//  Одна команда прибора
// ============================================================
bool ChannelThread::processCommands(Worker& w) {
    DeviceCommand cmd;
    {
        std::lock_guard<std::mutex> lock(w.cmdMutex);
        if (w.commands.empty()) return false;
        cmd = w.commands.front();
        w.commands.pop();
    }

    client_->setUnitId(w.device.addr);

    bool ok = false;
    std::string msg;

    if (!ensureConnected()) {
        publishResult(w.device.id, cmd.type, cmd.slot, cmd.start_step, false,
                      "нет связи: " + client_->lastError());
        return true;
    }

    switch (cmd.type) {

    // -------- Записать программу в слот --------
    case CommandType::LoadProgram: {
        do {
            // 1. Прибор должен быть в «Стоп» или в «Завершено»
            std::vector<uint16_t> m;
            if (!client_->readHoldingRegisters(0x0011, 1, m)) {
                msg = "не удалось прочитать режим: " + client_->lastError();
                break;
            }
            if (m[0] == 3) {
                // Программа завершена: снимаем состояние, иначе прибор не даст
                // записать новую программу.
                std::string resetErr;
                if (!resetCompletedProgram(*client_, resetErr)) {
                    msg = resetErr;
                    break;
                }
                updateState(w, [](DeviceState& s) { s.mode = 0; });
            } else if (m[0] != 0) {
                msg = "прибор не в режиме Стоп, загрузка невозможна";
                break;
            }

            // 2. Проверка номера программы
            if (cmd.slot < 1 || cmd.slot > 3) {
                msg = "неверный номер программы (должен быть 1..3)";
                break;
            }

            // 3. Валидация шагов
            bool bad = false;
            for (const auto& s : cmd.steps) {
                if (s.temp < 0 || s.temp > 1260) {
                    msg = "температура вне диапазона (0..1260)"; bad = true; break;
                }
                if (s.rate_min < 0 || s.rate_min > 1092) {
                    msg = "время роста вне диапазона (0..1092)"; bad = true; break;
                }
                if (s.hold_min < 0 || s.hold_min > 1092) {
                    msg = "время выдержки вне диапазона (0..1092)"; bad = true; break;
                }
            }
            if (bad) break;

            // 4. 20 регистров: 5 шагов × (уставка, dot, время роста, выдержка)
            std::vector<uint16_t> stepRegs;
            stepRegs.reserve(20);
            for (int i = 0; i < 5; ++i) {
                uint16_t t = 0, r = 0, h = 0;
                if (i < static_cast<int>(cmd.steps.size())) {
                    t = static_cast<uint16_t>(cmd.steps[i].temp);
                    r = static_cast<uint16_t>(cmd.steps[i].rate_min);
                    h = static_cast<uint16_t>(cmd.steps[i].hold_min);
                }
                stepRegs.push_back(t);
                stepRegs.push_back(0);   // dot = 0 (целые градусы)
                stepRegs.push_back(r);
                stepRegs.push_back(h);
            }

            // 5. Масштаб времени
            if (!client_->writeHoldingRegisters(0x0100,
                    { static_cast<uint16_t>(cmd.t_scl) })) {
                msg = "ошибка записи t.SCL: " + client_->lastError();
                break;
            }

            // 6. Шаги в нужный слот
            if (!client_->writeHoldingRegisters(slotBase(cmd.slot), stepRegs)) {
                msg = "ошибка записи шагов: " + client_->lastError();
                break;
            }

            // 7. Выбрать программу
            // Номер текущей программы — оперативный параметр: по инструкции
            // ТРМ251 его пишут функций 0x06, а не 0x10.
            if (!client_->writeSingleRegister(0x000F,
                    static_cast<uint16_t>(cmd.slot))) {
                msg = "ошибка записи номера программы: " + client_->lastError();
                break;
            }

            // Проверка обратным чтением: не сообщаем об успехе, пока прибор
            // не вернул записанные шаги без расхождений.
            {
                std::vector<uint16_t> readback;
                if (!client_->readHoldingRegisters(slotBase(cmd.slot), 20, readback) ||
                    readback.size() < 20 || readback != stepRegs) {
                    msg = "ошибка проверки записи шагов: прибор вернул другие значения";
                    break;
                }
            }

            updateState(w, [&](DeviceState& s) {
                s.program = cmd.slot;

                // Храним все 5 шагов: пустые — с temp = 0 (как в приборе)
                std::vector<Step> five(5);
                for (int i = 0; i < 5; ++i) {
                    five[i].number = i + 1;
                    if (i < static_cast<int>(cmd.steps.size())) {
                        five[i] = cmd.steps[i];
                        five[i].number = i + 1;
                    }
                }
                s.slotSteps[cmd.slot - 1] = five;
                s.activeSteps = cmd.steps;
            });
            ok  = true;
            msg = "программа загружена в слот " + std::to_string(cmd.slot);
        } while (false);
        break;
    }

    // -------- Старт выбранной программы --------
    case CommandType::Start: {
        do {
            if (cmd.slot < 1 || cmd.slot > 3) {
                msg = "не указан номер программы для запуска";
                break;
            }
            if (cmd.start_step < 1 || cmd.start_step > 5) {
                msg = "не указан номер шага для запуска (должен быть 1..5)";
                break;
            }

            std::vector<uint16_t> m;
            if (!client_->readHoldingRegisters(0x0011, 1, m)) {
                msg = "не удалось прочитать режим: " + client_->lastError();
                break;
            }

            // До любых записей проверяем, что выбранный шаг действительно
            // задан в программе. Иначе пуск с пустого шага может привести
            // к неожиданному поведению прибора.
            const uint16_t stepAddr = static_cast<uint16_t>(
                slotBase(cmd.slot) + (cmd.start_step - 1) * 4);
            std::vector<uint16_t> stepTemp;
            if (!client_->readHoldingRegisters(stepAddr, 1, stepTemp) ||
                stepTemp.empty()) {
                msg = "не удалось прочитать шаг " +
                      std::to_string(cmd.start_step) + " программы " +
                      std::to_string(cmd.slot) + ": " + client_->lastError();
                break;
            }
            if (stepTemp[0] == 0) {
                msg = "шаг " + std::to_string(cmd.start_step) + " программы " +
                      std::to_string(cmd.slot) + " не задан в приборе";
                break;
            }

            // 0 — Стоп, 3 — «программа технолога завершена»: из него тоже
            // можно запускать, но сначала нужно снять прибор со «Стоп»-состояния
            // завершения. Остальные режимы (работа, настройка, авария) не трогаем.
            if (m[0] == 3) {
                std::string resetErr;
                if (!resetCompletedProgram(*client_, resetErr)) {
                    msg = resetErr;
                    break;
                }
                updateState(w, [](DeviceState& s) { s.mode = 0; });
            } else if (m[0] != 0) {
                msg = "прибор не в режиме Стоп, запуск невозможен";
                break;
            }

            // Выбрать программу и запустить её
            // 0x000F и 0x0010 — оперативные параметры. По таблице Б.1
            // инструкции ТРМ251 запись оперативных параметров выполняется
            // функцией 0x06. Функция 0x10 (запись группы) для них не годится:
            // прибор подтверждал запись, но значение не менялось.
            if (!client_->writeSingleRegister(0x000F,
                    static_cast<uint16_t>(cmd.slot))) {
                msg = "ошибка выбора программы: " + client_->lastError();
                break;
            }

            // Номер текущего шага можно записывать только в режиме «Стоп».
            // Пишем его после выбора программы: выбор программы может
            // сбросить шаг на первый.
            if (!client_->writeSingleRegister(0x0010,
                    static_cast<uint16_t>(cmd.start_step))) {
                msg = "ошибка выбора начального шага: " + client_->lastError();
                break;
            }

            // До пуска убеждаемся, что прибор действительно принял выбор
            // программы и шага. Если значение не изменилось, не запускаем
            // печь с неизвестного шага вообще: сообщаем ошибку и выходим.
            std::vector<uint16_t> selected;
            if (!client_->readHoldingRegisters(0x000F, 2, selected) ||
                selected.size() < 2) {
                msg = "не удалось проверить выбранный шаг перед пуском: " +
                      client_->lastError();
                break;
            }
            const int selectedProgram = selected[0];
            const int selectedStep = selected[1];
            if (selectedProgram != cmd.slot ||
                selectedStep != cmd.start_step) {
                updateState(w, [&](DeviceState& s) {
                    s.program = selectedProgram;
                    s.step = selectedStep;
                });
                msg = "прибор не принял выбор программы " +
                      std::to_string(cmd.slot) + " и шага " +
                      std::to_string(cmd.start_step) + " (установлены программа " +
                      std::to_string(selectedProgram) + ", шаг " +
                      std::to_string(selectedStep) + "); пуск не выполнялся";
                break;
            }

            if (!client_->writeSingleCoil(0x0050, true)) {
                msg = "ошибка запуска: " + client_->lastError();
                break;
            }

            // Катушка принята — пуск инициирован нашей командой, даже если
            // подтверждение ниже не удастся. Это не даст журналу ошибочно
            // записать такой пуск как внешний.
            w.modeTracker.noteOwnCommandSucceeded(CommandType::Start, cmd.slot);

            // Запись принята прибором, но это ещё не значит, что он реально
            // начал с выбранного шага. Читаем состояние до подтверждения.
            bool confirmed = false;
            bool gotState = false;
            bool sawWrongRunning = false;
            int gotMode = -1, gotProgram = -1, gotStep = -1;
            int wrongProgram = -1, wrongStep = -1;
            std::string readErr;
            for (int attempt = 0; attempt < 10 && !confirmed; ++attempt) {
                wxMilliSleep(100);
                std::vector<uint16_t> st;
                if (!client_->readHoldingRegisters(0x0003, 15, st) ||
                    st.size() < 15) {
                    readErr = client_->lastError();
                    continue;
                }
                gotState = true;
                gotProgram = st[12];
                gotStep = st[13];
                gotMode = st[14];
                if (gotMode == 1 && gotProgram == cmd.slot &&
                    gotStep == cmd.start_step) {
                    confirmed = true;
                } else if (gotMode == 1 && !sawWrongRunning) {
                    sawWrongRunning = true;
                    wrongProgram = gotProgram;
                    wrongStep = gotStep;
                }
            }

            if (confirmed) {
                updateState(w, [&](DeviceState& s) {
                    s.program = cmd.slot;
                    s.step    = gotStep;
                    s.mode    = 1;
                });
                ok = true;
                msg = "программа " + std::to_string(cmd.slot) +
                      " запущена с шага " + std::to_string(cmd.start_step);
                break;
            }

            if (sawWrongRunning) {
                msg = "прибор начал выполнение с шага " +
                      std::to_string(wrongStep) + " программы " +
                      std::to_string(wrongProgram) + " вместо шага " +
                      std::to_string(cmd.start_step) + " программы " +
                      std::to_string(cmd.slot);
            } else if (gotState) {
                msg = "прибор не подтвердил запуск с шага " +
                      std::to_string(cmd.start_step) + " (режим " +
                      std::to_string(gotMode) + ", программа " +
                      std::to_string(gotProgram) + ", шаг " +
                      std::to_string(gotStep) + ")";
            } else {
                msg = "не удалось подтвердить запуск с шага " +
                      std::to_string(cmd.start_step) + ": " +
                      (readErr.empty() ? std::string("нет ответа") : readErr);
            }

            // Безопасный откат: если шаг не подтвердился, не оставляем печь
            // работающей по неизвестному сценарию.
            if (client_->writeSingleCoil(0x0050, false)) {
                w.modeTracker.noteOwnCommandSucceeded(CommandType::Stop, 0);
                updateState(w, [](DeviceState& s) { s.mode = 0; });
                msg += "; выполнение остановлено";
            } else {
                msg += "; не удалось остановить: " + client_->lastError();
                if (gotState) {
                    updateState(w, [&](DeviceState& s) {
                        s.mode = gotMode;
                        s.program = gotProgram;
                        s.step = gotStep;
                    });
                }
            }
        } while (false);
        break;
    }

    // -------- Стоп --------
    case CommandType::Stop: {
        std::vector<uint16_t> m;
        if (!client_->readHoldingRegisters(0x0011, 1, m) || m.empty()) {
            msg = "не удалось прочитать режим: " + client_->lastError();
            break;
        }
        if (m[0] == 3) {
            std::string resetErr;
            if (!resetCompletedProgram(*client_, resetErr)) {
                msg = resetErr;
                break;
            }
            updateState(w, [](DeviceState& s) { s.mode = 0; });
            ok = true;
            msg = "состояние «Завершено» сброшено, прибор в «Стоп»";
            break;
        }
        if (m[0] == 0) {
            updateState(w, [](DeviceState& s) { s.mode = 0; });
            ok = true;
            msg = "прибор уже в «Стоп»";
            break;
        }
        if (!client_->writeSingleCoil(0x0050, false)) {
            msg = "ошибка останова: " + client_->lastError();
            break;
        }
        updateState(w, [](DeviceState& s) { s.mode = 0; });
        ok  = true;
        msg = "программа остановлена";
        break;
    }

    // -------- Прочитать программы из прибора --------
    case CommandType::ReadConfig: {
        bool any = false;
        std::string lastSlotError;
        for (int k = 0; k < 3; ++k) {
            client_->setUnitId(w.device.addr);
            std::vector<Step> steps;
            std::string slotError;
            if (!readSlot(w, k + 1, steps, slotError)) {
                lastSlotError = slotError;
                continue;
            }
            any = true;
            updateState(w, [&](DeviceState& s) { s.slotSteps[k] = steps; });
        }
        if (!any) {
            msg = "не удалось прочитать программы: " +
                  (lastSlotError.empty() ? client_->lastError() : lastSlotError);
            break;
        }
        ok  = true;
        msg = "программы прочитаны из прибора";
        break;
    }

    } // switch

    // Успешный Stop не должен выглядеть в журнале как команда с панели.
    // Start отмечается сразу после принятой катушки (см. выше).
    if (ok && cmd.type == CommandType::Stop)
        w.modeTracker.noteOwnCommandSucceeded(cmd.type, cmd.slot);

    publishResult(w.device.id, cmd.type, cmd.slot, cmd.start_step, ok, msg);
    publishState(w);
    return true;
}

// ============================================================
//  Главный цикл канала
// ============================================================
wxThread::ExitCode ChannelThread::Entry() {
    client_ = makeClient();

    while (!stopFlag_ && !TestDestroy()) {
        // 1. Команды всех приборов канала
        for (auto& w : workers_) {
            if (stopFlag_ || TestDestroy()) break;
            while (true) {
                bool hasCommand = false;
                {
                    // Только проверить очередь: processCommands сам её заберёт
                    // и заблокирует мьютекс на время работы с прибором.
                    std::lock_guard<std::mutex> lock(w->cmdMutex);
                    hasCommand = !w->commands.empty();
                }
                if (!hasCommand) break;
                if (!processCommands(*w)) break;
            }
        }
        // Только если до этого связь с хотя бы одной печью была —
        // иначе на старте получится лишняя пауза перед первым connect().
        bool hadConnected = false;
        for (auto& w : workers_) {
            std::lock_guard<std::mutex> lock(w->stateMutex);
            if (w->state.connected) { hadConnected = true; break; }
        }
        if (hadConnected && client_ && !client_->isConnected() &&
            !reconnectPausePending_)
            reconnectPausePending_ = true;

        // 2. Связь
        if (!ensureConnectedWithRetries()) {
            std::string err = client_->lastError();
            if (err.empty()) err = "не удалось подключиться";
            markAllDisconnected("подключение: " + err);
            reconnectPausePending_ = true;
            waitInterval();
            continue;
        }

        // 3. Опрос приборов по кругу
        for (auto& w : workers_) {
            if (stopFlag_ || TestDestroy()) break;
            pollWorker(*w);
        }

        waitInterval();
    }

    if (client_) client_->disconnect();
    return static_cast<ExitCode>(0);
}
