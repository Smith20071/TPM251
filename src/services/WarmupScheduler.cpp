#include "services/WarmupScheduler.h"
#include "data/Database.h"
#include "data/DeviceRepository.h"
#include "modbus/DeviceManager.h"
#include "utils/Logger.h"

#include <sqlite3.h>
#include <algorithm>
#include <ctime>

namespace {

long long nowSec() {
    return static_cast<long long>(std::time(nullptr));
}

wxString fmtTs(long long ticks) {
    if (ticks <= 0) return wxString("—");
    wxDateTime dt(static_cast<time_t>(ticks));
    return dt.Format("%d.%m.%Y %H:%M");
}

std::string colText(sqlite3_stmt* st, int idx) {
    const unsigned char* p = sqlite3_column_text(st, idx);
    return p ? reinterpret_cast<const char*>(p) : std::string();
}

const char* kArmed = "armed";
const char* kStarting = "starting";
const char* kRunning = "running";
const char* kError = "error";

} // namespace

WarmupScheduler::WarmupScheduler(Database& db, DeviceManager& devices)
    : db_(db), devices_(devices) {}

// ============================================================
//  Чтение/запись warmup_tasks
// ============================================================

std::vector<WarmupTask> WarmupScheduler::loadTasks(Database& db) {
    std::vector<WarmupTask> out;
    sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT device_id, slot, temp, ramp_min, hold_min, extra_min, "
        "       start_at, ready_at, started_at, status, message, "
        "       created_at, updated_at "
        "FROM warmup_tasks ORDER BY device_id";
    if (sqlite3_prepare_v2(db.handle(), sql, -1, &st, nullptr) != SQLITE_OK)
        return out;
    while (sqlite3_step(st) == SQLITE_ROW) {
        WarmupTask t;
        t.device_id = sqlite3_column_int(st, 0);
        t.slot      = sqlite3_column_int(st, 1);
        t.temp      = sqlite3_column_int(st, 2);
        t.ramp_min  = sqlite3_column_int(st, 3);
        t.hold_min  = sqlite3_column_int(st, 4);
        t.extra_min = sqlite3_column_int(st, 5);
        t.start_at  = sqlite3_column_int64(st, 6);
        t.ready_at  = sqlite3_column_int64(st, 7);
        t.started_at = sqlite3_column_int64(st, 8);
        t.status    = colText(st, 9);
        t.message   = colText(st, 10);
        t.created_at = sqlite3_column_int64(st, 11);
        t.updated_at = sqlite3_column_int64(st, 12);
        out.push_back(t);
    }
    sqlite3_finalize(st);
    return out;
}

bool WarmupScheduler::loadTask(Database& db, int deviceId, WarmupTask& out) {
    for (const auto& t : loadTasks(db)) {
        if (t.device_id == deviceId) { out = t; return true; }
    }
    return false;
}

bool WarmupScheduler::saveTask(Database& db, const WarmupTask& t) {
    sqlite3_stmt* st = nullptr;
    const char* sql =
        "INSERT OR REPLACE INTO warmup_tasks "
        "(device_id, slot, temp, ramp_min, hold_min, extra_min, "
        " start_at, ready_at, started_at, status, message, created_at, updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)";
    if (sqlite3_prepare_v2(db.handle(), sql, -1, &st, nullptr) != SQLITE_OK)
        return false;
    sqlite3_bind_int (st, 1, t.device_id);
    sqlite3_bind_int (st, 2, t.slot);
    sqlite3_bind_int (st, 3, t.temp);
    sqlite3_bind_int (st, 4, t.ramp_min);
    sqlite3_bind_int (st, 5, t.hold_min);
    sqlite3_bind_int (st, 6, t.extra_min);
    sqlite3_bind_int64(st, 7, t.start_at);
    sqlite3_bind_int64(st, 8, t.ready_at);
    sqlite3_bind_int64(st, 9, t.started_at);
    sqlite3_bind_text(st, 10, t.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 11, t.message.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 12, t.created_at);
    sqlite3_bind_int64(st, 13, t.updated_at);
    const bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

bool WarmupScheduler::deleteTask(Database& db, int deviceId) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db.handle(),
            "DELETE FROM warmup_tasks WHERE device_id=?", -1, &st, nullptr) != SQLITE_OK)
        return false;
    sqlite3_bind_int(st, 1, deviceId);
    const bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

// ============================================================
//  Публичные запросы
// ============================================================

std::vector<WarmupTask> WarmupScheduler::listTasks() const {
    return loadTasks(db_);
}

bool WarmupScheduler::getTask(int deviceId, WarmupTask& out) const {
    return loadTask(db_, deviceId, out);
}

bool WarmupScheduler::isActive(int deviceId) const {
    WarmupTask t;
    return getTask(deviceId, t) && t.isActive();
}

bool WarmupScheduler::isRunningOrStarting(int deviceId) const {
    WarmupTask t;
    if (!getTask(deviceId, t)) return false;
    return t.status == kStarting || t.status == kRunning;
}

bool WarmupScheduler::hasAnyActive() const {
    for (const auto& t : loadTasks(db_))
        if (t.isActive()) return true;
    return false;
}

int WarmupScheduler::recoverySec(int deviceId) const {
    DeviceRepository repo(db_);
    Device d;
    if (!repo.getById(deviceId, d)) return 30;
    return std::max(0, d.recovery_sec);
}

bool WarmupScheduler::takeNotice(Notice& out) {
    if (notices_.empty()) return false;
    out = notices_.front();
    notices_.erase(notices_.begin());
    return true;
}

void WarmupScheduler::pushNotice(int deviceId, const wxString& text, bool error) {
    Notice n;
    n.deviceId = deviceId;
    n.text = text;
    n.error = error;
    notices_.push_back(n);
    if (notices_.size() > 100) notices_.erase(notices_.begin());
}

// ============================================================
//  Чистые помощники
// ============================================================

std::vector<Step> WarmupScheduler::stepsFor(const WarmupTask& task) {
    std::vector<Step> steps(5);
    for (int i = 0; i < 5; ++i) {
        steps[i].number = i + 1;
        steps[i].temp = 0;
        steps[i].rate_min = 0;
        steps[i].hold_min = 0;
    }
    // Шаг 1: выход на уставку T0 (защита футеровки) и основная выдержка dT.
    steps[0].temp = task.temp;
    steps[0].rate_min = task.ramp_min;
    steps[0].hold_min = task.hold_min;
    // Шаг 2: та же уставка, выход 0 мин (проверено на ТРМ251),
    // дополнительный подогрев после готовности.
    steps[1].temp = task.temp;
    steps[1].rate_min = 0;
    steps[1].hold_min = task.extra_min;
    return steps;
}

bool WarmupScheduler::matchesRunning(const WarmupTask& task,
                                     const DeviceState& state) {
    if (state.mode != 1) return false;
    if (state.program != task.slot) return false;
    if (state.step < 1 || state.step > 2) return false;
    if (task.slot < 1 || task.slot > 3) return false;
    const std::vector<Step>& actual = state.slotSteps[task.slot - 1];
    if (actual.size() < 2) return false;
    const std::vector<Step> expected = stepsFor(task);
    for (int i = 0; i < 2; ++i) {
        if (actual[i].temp != expected[i].temp ||
            actual[i].rate_min != expected[i].rate_min ||
            actual[i].hold_min != expected[i].hold_min)
            return false;
    }
    return true;
}

wxDateTime WarmupScheduler::nextOccurrence(int readyMinOfDay, int totalMinutes,
                                           const wxDateTime& now) {
    if (readyMinOfDay < 0) readyMinOfDay = 0;
    if (readyMinOfDay > 23 * 60 + 59) readyMinOfDay = 23 * 60 + 59;
    if (totalMinutes < 0) totalMinutes = 0;
    wxDateTime candidate = now;
    candidate.SetHour(readyMinOfDay / 60);
    candidate.SetMinute(readyMinOfDay % 60);
    candidate.SetSecond(0);
    candidate.SetMillisecond(0);
    const long long totalSec = static_cast<long long>(totalMinutes) * 60;
    const long long nowTicks = static_cast<long long>(now.GetTicks());
    // Обычно достаточно одной-двух итераций; запас на большие T0+dT.
    for (int i = 0; i < 400; ++i) {
        const long long readyTicks = static_cast<long long>(candidate.GetTicks());
        if (readyTicks - totalSec > nowTicks)
            return candidate;
        candidate.Add(wxDateSpan::Day());
    }
    return candidate;
}

// ============================================================
//  Взведение / отмена
// ============================================================

bool WarmupScheduler::arm(const WarmupTask& in, wxString& error) {
    if (in.device_id < 1 || in.device_id > 8) {
        error = "Неверный номер печи.";
        return false;
    }
    if (in.slot < 1 || in.slot > 3) {
        error = "Номер программы (ПРГ) должен быть от 1 до 3.";
        return false;
    }
    if (in.temp < 1 || in.temp > 1260) {
        error = "Температура прогрева должна быть от 1 до 1260 °C.";
        return false;
    }
    if (in.ramp_min < 0 || in.ramp_min > 1092) {
        error = "Время выхода должно быть от 0 до 1092 минут.";
        return false;
    }
    if (in.hold_min < 1 || in.hold_min > 1092) {
        error = "Время выдержки должно быть от 1 до 1092 минут.";
        return false;
    }
    if (in.extra_min < 1 || in.extra_min > 1092) {
        error = "Дополнительный подогрев должен быть от 1 до 1092 минут.";
        return false;
    }
    const long long expectedStart =
        in.ready_at - static_cast<long long>(in.ramp_min + in.hold_min) * 60;
    if (in.ready_at <= 0 || in.start_at <= 0 || in.start_at != expectedStart) {
        error = "Не удалось согласовать время старта и готовности.";
        return false;
    }
    const long long now = nowSec();
    if (in.start_at <= now) {
        error = "Расчётный старт уже в прошлом — выберите более позднее время готовности.";
        return false;
    }

    WarmupTask existing;
    if (loadTask(db_, in.device_id, existing)) {
        if (existing.status == kStarting || existing.status == kRunning) {
            error = "Прогрев этой печи уже запускается или идёт. "
                    "Дождитесь завершения или остановите его.";
            return false;
        }
    }

    WarmupTask t = in;
    t.status = kArmed;
    t.message.clear();
    t.started_at = 0;
    t.created_at = now;
    t.updated_at = now;
    if (!saveTask(db_, t)) {
        error = "Не удалось сохранить задание прогрева в базе данных.";
        return false;
    }
    runtime_.erase(t.device_id);
    EventLog::write(EventType::WarmupArmed,
        wxString::Format("Устройство %d: прогрев к %s (старт %s), %d °C, ПРГ %d, "
                         "выход %d мин, выдержка %d мин, доп. подогрев %d мин",
                         t.device_id, fmtTs(t.ready_at), fmtTs(t.start_at),
                         t.temp, t.slot, t.ramp_min, t.hold_min, t.extra_min),
        t.device_id);
    pushNotice(t.device_id,
        wxString::Format("Печь %d: прогрев запланирован на %s (старт %s)",
                         t.device_id, fmtTs(t.ready_at), fmtTs(t.start_at)),
        false);
    bump();
    return true;
}

bool WarmupScheduler::cancel(int deviceId, const wxString& reason) {
    WarmupTask t;
    if (!loadTask(db_, deviceId, t)) return false;
    if (!deleteTask(db_, deviceId)) return false;
    runtime_.erase(deviceId);
    EventLog::write(EventType::WarmupCancelled,
        wxString::Format("Устройство %d: %s", deviceId, reason), deviceId);
    pushNotice(deviceId, wxString::Format("Печь %d: %s", deviceId, reason), false);
    bump();
    return true;
}

bool WarmupScheduler::clearError(int deviceId) {
    WarmupTask t;
    if (!loadTask(db_, deviceId, t) || t.status != kError) return false;
    if (!deleteTask(db_, deviceId)) return false;
    runtime_.erase(deviceId);
    bump();
    return true;
}

// ============================================================
//  Переходы состояний
// ============================================================

void WarmupScheduler::markRunning(WarmupTask& task, long long now) {
    task.status = kRunning;
    task.started_at = now;
    task.message.clear();
    task.updated_at = now;
    saveTask(db_, task);
    EventLog::write(EventType::WarmupStarted,
        wxString::Format("Устройство %d: плановый прогрев запущен, %d °C, ПРГ %d, "
                         "готовность %s",
                         task.device_id, task.temp, task.slot,
                         fmtTs(task.ready_at)),
        task.device_id);
    pushNotice(task.device_id,
        wxString::Format("Печь %d: плановый прогрев запущен", task.device_id),
        false);
    bump();
}

void WarmupScheduler::failTask(WarmupTask& task, const wxString& message,
                               long long now) {
    task.status = kError;
    task.message = message.utf8_string();
    task.updated_at = now;
    saveTask(db_, task);
    runtime_.erase(task.device_id);
    EventLog::write(EventType::WarmupError,
        wxString::Format("Устройство %d: прогрев не запущен: %s",
                         task.device_id, message),
        task.device_id);
    pushNotice(task.device_id,
        wxString::Format("Печь %d: прогрев не запущен: %s",
                         task.device_id, message),
        true);
    bump();
}

void WarmupScheduler::removeTask(WarmupTask& task, EventType eventType,
                                 const wxString& details, long long now) {
    deleteTask(db_, task.device_id);
    runtime_.erase(task.device_id);
    EventLog::write(eventType, details, task.device_id);
    pushNotice(task.device_id, details, false);
    task.updated_at = now;
    bump();
}

// ============================================================
//  Запуск в момент времени старта
// ============================================================

void WarmupScheduler::attemptStart(const WarmupTask& task, long long now) {
    const int id = task.device_id;
    Runtime& rt = runtime_[id];
    if (rt.cmdPending) return;

    const DeviceState st = devices_.getState(id);
    if (!st.connected) {
        // Связи нет — ждём; окно recovery_sec проверяется в tick().
        return;
    }

    if (st.mode == 1) {
        WarmupTask cur;
        if (!loadTask(db_, id, cur)) return;
        if (task.slot < 1 || task.slot > 3 ||
            st.slotSteps[task.slot - 1].size() < 2) {
            // Шаги программы ещё не прочитаны из прибора — подождём.
            return;
        }
        if (matchesRunning(cur, st)) {
            // Старт уже состоялся (например, ответ на команду потерян
            // или приложение перезапустилось).
            markRunning(cur, now);
        } else {
            failTask(cur, "Устройство занято другой программой — прогрев отменён", now);
        }
        return;
    }
    if (st.mode == 2) {
        WarmupTask cur;
        if (loadTask(db_, id, cur))
            failTask(cur, "Устройство в аварии — прогрев отменён", now);
        return;
    }
    if (st.mode != 0 && st.mode != 3) {
        // «Настройка» и прочие промежуточные режимы — ждём до конца окна.
        rt.lastError = "прибор не в режиме «Стоп» или «Завершено»";
        return;
    }

    DeviceCommand cmd;
    cmd.type = CommandType::LoadProgram;
    cmd.slot = task.slot;
    cmd.t_scl = 0;                      // минуты
    cmd.steps = stepsFor(task);
    rt.cmdPending = true;
    rt.pendingType = static_cast<int>(CommandType::LoadProgram);
    rt.attempted = true;
    devices_.sendCommand(id, cmd);
}

void WarmupScheduler::tick() {
    const long long now = nowSec();
    const bool firstTick = firstTick_;
    firstTick_ = false;
    std::vector<WarmupTask> tasks = loadTasks(db_);
    for (auto& t : tasks) {
        if (t.status == kArmed) {
            if (now < t.start_at) continue;
            if (firstTick && now > t.start_at + 5) {
                // Приложение не работало в момент старта — задним числом
                // прогрев не запускаем.
                WarmupTask cur = t;
                failTask(cur,
                    "Пропущено: время старта прошло, пока HeatControl не работал",
                    now);
                continue;
            }
            t.status = kStarting;
            t.updated_at = now;
            saveTask(db_, t);
            runtime_[t.device_id].attempted = false;
            runtime_[t.device_id].lastError.clear();
            bump();
        }

        if (t.status == kStarting) {
            Runtime& rt = runtime_[t.device_id];
            if (rt.cmdPending) continue;
            const int rec = recoverySec(t.device_id);
            const long long deadline = t.start_at + rec;
            if (now > deadline) {
                WarmupTask cur;
                if (!loadTask(db_, t.device_id, cur)) continue;
                wxString msg;
                if (!rt.attempted && rt.lastError.empty()) {
                    msg = wxString::Format(
                        "Пропущено: время старта прошло, запуск не выполнялся "
                        "(окно %d с)", rec);
                } else {
                    msg = wxString::Format(
                        "Не удалось запустить прогрев за %d с", rec);
                    if (!rt.lastError.empty())
                        msg += ": " + wxString::FromUTF8(rt.lastError);
                }
                failTask(cur, msg, now);
                continue;
            }
            if (now < rt.nextRetryAt) continue;
            attemptStart(t, now);
            continue;
        }

        if (t.status == kRunning) {
            const DeviceState st = devices_.getState(t.device_id);
            if (!st.connected) continue;   // ТРМ251 работает автономно, ждём связь
            if (st.mode == 1 && matchesRunning(t, st)) continue;
            if (st.mode == 1 &&
                (t.slot < 1 || t.slot > 3 ||
                 st.slotSteps[t.slot - 1].size() < 2))
                continue;   // шаги ещё не прочитаны — не делаем выводов
            WarmupTask cur;
            if (!loadTask(db_, t.device_id, cur)) continue;
            if (st.mode == 3) {
                removeTask(cur, EventType::WarmupFinished,
                    wxString::Format("Устройство %d: прогрев завершён", t.device_id),
                    now);
            } else if (st.mode == 2) {
                failTask(cur, "Авария устройства во время прогрева", now);
            } else if (st.mode == 0) {
                removeTask(cur, EventType::WarmupInterrupted,
                    wxString::Format("Устройство %d: прогрев прерван (остановлен)",
                                     t.device_id), now);
            } else if (st.mode == 1) {
                removeTask(cur, EventType::WarmupInterrupted,
                    wxString::Format("Устройство %d: прогрев прерван — в приборе "
                                     "запущена другая программа", t.device_id),
                    now);
            }
        }
    }
}

// ============================================================
//  Результаты команд ChannelThread
// ============================================================

bool WarmupScheduler::onCommandResult(const CommandResult& res) {
    const int id = res.deviceId;
    auto it = runtime_.find(id);
    if (it == runtime_.end() || !it->second.cmdPending) return false;
    Runtime& rt = it->second;
    if (static_cast<int>(res.type) != rt.pendingType) return false;

    WarmupTask task;
    const bool haveTask = loadTask(db_, id, task);
    if (!haveTask || (task.status != kStarting && task.status != kArmed)) {
        rt.cmdPending = false;
        rt.pendingType = 0;
        return false;
    }

    rt.cmdPending = false;
    rt.pendingType = 0;
    const long long now = nowSec();

    if (res.success) {
        if (res.type == CommandType::LoadProgram) {
            // Программа записана и проверена обратным чтением — запускаем.
            DeviceCommand cmd;
            cmd.type = CommandType::Start;
            cmd.slot = task.slot;
            cmd.start_step = 1;
            rt.cmdPending = true;
            rt.pendingType = static_cast<int>(CommandType::Start);
            rt.attempted = true;
            devices_.sendCommand(id, cmd);
            return true;
        }
        if (res.type == CommandType::Start) {
            markRunning(task, now);
            return true;
        }
        return true;
    }

    // Ошибка загрузки/старта: повторяем в пределах окна recovery_sec.
    rt.attempted = true;
    rt.lastError = res.message;
    rt.nextRetryAt = now + 2;
    return true;
}
