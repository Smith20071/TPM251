#include "services/PidTestController.h"

#include "data/DeviceRepository.h"
#include "services/EventLog.h"
#include "services/PidTestRegistry.h"
#include "Version.h"

#include <algorithm>
#include <cmath>

namespace {

wxString fmtSeconds(double sec) {
    const int s = static_cast<int>(std::llround(std::max(0.0, sec)));
    return wxString::Format("%02d:%02d:%02d", s / 3600, (s % 3600) / 60, s % 60);
}

wxString fmtMinSec(double sec) {
    const int s = static_cast<int>(std::llround(std::max(0.0, sec)));
    return wxString::Format("%02d:%02d", s / 60, s % 60);
}

double parseStamp(const std::string& stamp) {
    if (stamp.empty()) return 0.0;
    wxDateTime t;
    if (!t.ParseFormat(wxString::FromUTF8(stamp.c_str()), "%Y-%m-%d %H:%M:%S"))
        return 0.0;
    if (!t.IsValid()) return 0.0;
    return static_cast<double>(t.GetTicks());
}

wxString resultTitle(int testNo, int deviceId, const wxString& deviceName) {
    return wxString::Format("ПИД-тест №%d — печь %d (%s)", testNo, deviceId, deviceName);
}

} // namespace

PidTestController::PidTestController(Database& db, DeviceManager& devices)
    : db_(db), devices_(devices) {}

PidTestController::~PidTestController() {}

double PidTestController::nowEpoch() const {
    return static_cast<double>(wxDateTime::Now().GetTicks());
}

double PidTestController::elapsedSeconds() const {
    return startEpoch_ > 0.0 ? std::max(0.0, nowEpoch() - startEpoch_) : 0.0;
}

wxString PidTestController::configText() const {
    const wxString cycles = cfg_.autoCycles
        ? wxString("авто (по устойчивости)")
        : wxString::Format("%d (вручную)", cfg_.minCycles);
    wxString s = wxString::Format(
        "уставка=%d °C; HYS.C=%.1f °C; tHP=%.2f с; t.L=%.3f с; "
        "max_temp=%.1f °C; max_time=%d мин; циклы=%s; ПРГ %d",
        static_cast<int>(std::llround(cfg_.setpoint)), cfg_.hys, cfg_.thpSec,
        cfg_.tlSec, cfg_.maxTemp, cfg_.maxTimeSec / 60, cycles, slot_);
    if (cfg_.preheatEnabled)
        s += wxString::Format(
            "; прогрев=вкл (шаг 1: %.0f °C, выход %d мин, выдержка %d мин)",
            cfg_.preheatTemp, cfg_.preheatRampMin, cfg_.preheatHoldMin);
    else
        s += "; прогрев=выкл";
    return s;
}

wxString PidTestController::gapText() const {
    wxString s = wxString::Format(
        "макс. пропуск связи=%.0f с; суммарно пропусков=%.0f с; порог=%.0f с",
        maxGapSec_, totalGapSec_, gapThresholdSec_);
    if (gapWarn_)
        s += "; ВНИМАНИЕ: пропуск связи превысил порог — результат может быть неточен";
    return s;
}

wxString PidTestController::makeMetricsText(const pidtune::Recommendation* rec) const {
    wxString s;
    if (rec) {
        s = wxString::Format(
            "Pu=%.1f с; a=%.2f °C; скважность=%.1f %%; Ku=%.4f; Kc=%.4f; "
            "Pb=%.3f °C; ti=%s (%d с); Td=%.2f с; td.ti=%.4f; P.nom=%.0f %%; "
            "i.min=%.0f %%; i.UPr=%.0f %% (абсолютные пределы интеграла)",
            rec->pu, rec->amplitude, rec->dutyPct, rec->ku, rec->kc,
            rec->pb, fmtMinSec(rec->tiSec),
            static_cast<int>(std::llround(rec->tiSec)), rec->tdSec, rec->tdTi,
            rec->pNom, rec->iMin, rec->iUPr);
    } else {
        s = "рекомендация не выдана";
    }
    return s;
}

void PidTestController::sendStopCommand() {
    if (deviceId_ < 1) return;
    DeviceCommand stop;
    stop.type = CommandType::Stop;
    devices_.sendCommand(deviceId_, stop);
}

bool PidTestController::start(int deviceId, pidtune::Config cfg, wxString& error) {
    error.Clear();
    if (active_) {
        error = wxString::Format("Уже выполняется ПИД-тест (печь %d, тест №%d).",
                                 deviceId_, testNo_);
        return false;
    }
    if (deviceId < 1 || deviceId > 8) {
        error = "Неверный номер печи.";
        return false;
    }
    if (!(cfg.setpoint > 0.0) || cfg.setpoint > 1250.0) {
        error = "Не задана уставка теста (допустимо 1…1250 °C).";
        return false;
    }
    if (!(cfg.maxTemp > 0.0)) {
        error = "Не задан защитный предел max_temp. Без него тест не запускается.";
        return false;
    }
    if (cfg.setpoint > cfg.maxTemp + 1e-9) {
        error = "Уставка теста выше защитного предела max_temp.";
        return false;
    }
    if (!(cfg.hys > 0.0) || cfg.hys > 9999.0) {
        error = "Гистерезис HYS.C должен быть больше 0 °C.";
        return false;
    }
    if (cfg.maxTimeSec < 10 * 60 || cfg.maxTimeSec > 24 * 3600) {
        error = "Максимальное время теста должно быть в диапазоне 10 минут – 24 часа.";
        return false;
    }
    if (cfg.minCycles < 3 || cfg.minCycles > 5) {
        error = "Минимум полных циклов должен быть от 3 до 5.";
        return false;
    }
    if (cfg.preheatEnabled) {
        if (!(cfg.preheatTemp > 0.0) || cfg.preheatTemp > 1250.0) {
            error = "Не задана температура прогрева (допустимо 1…1250 °C).";
            return false;
        }
        if (cfg.preheatRampMin < 1 || cfg.preheatRampMin > 1092 ||
            cfg.preheatHoldMin < 1 || cfg.preheatHoldMin > 1092) {
            error = "Время выхода и выдержка прогрева должны быть от 1 до 1092 минут.";
            return false;
        }
    }
    if (!(cfg.thpSec > 0.0) || !(cfg.tlSec > 0.0)) {
        error = "Параметры ШИМ tHP и t.L должны быть больше 0.";
        return false;
    }

    DeviceRepository repo(db_);
    Device d;
    if (!repo.getById(deviceId, d)) {
        error = "Не удалось прочитать настройки печи.";
        return false;
    }
    if (!d.enable || !d.service) {
        error = "Печь отключена или не обслуживается — тест невозможен.";
        return false;
    }

    const DeviceState st = devices_.getState(deviceId);
    if (!st.connected) {
        error = "Нет связи с печью. Дождитесь связи и повторите запуск.";
        return false;
    }
    if (st.mode != 0 && st.mode != 3) {
        error = "Печь должна быть в режиме «Стоп» или «Завершено».";
        return false;
    }
    if (st.output != 0) {
        error = wxString::Format(
            "Выходная мощность печи сейчас %.1f %% (ожидается 0). "
            "Проверьте P.StP=0, P.min=0 и что печь стоит.", st.output / 10.0);
        return false;
    }
    if (!st.error.empty()) {
        error = "Прибор сообщает неисправность: " + wxString::FromUTF8(st.error.c_str());
        return false;
    }
    if (cfg.preheatEnabled && std::isfinite(st.temperature) &&
        st.temperature > cfg.preheatTemp + std::max(1.0, cfg.hys)) {
        error = wxString::Format(
            "Температура печи %.1f °C выше температуры прогрева %.0f °C. "
            "Остудите печь ниже температуры прогрева или измените её: "
            "при разных начальных условиях калибровка будет искажена.",
            st.temperature, cfg.preheatTemp);
        return false;
    }

    // Уставка шага прибора — целые °C. Округляем и фиксируем фактическое значение.
    cfg.setpoint = static_cast<double>(std::llround(cfg.setpoint));
    if (cfg.preheatEnabled) {
        cfg.preheatTemp = static_cast<double>(std::llround(cfg.preheatTemp));
        if (!(cfg.preheatTemp > 0.0) || cfg.preheatTemp >= cfg.setpoint) {
            error = "Температура прогрева должна быть ниже уставки калибровки.";
            return false;
        }
    }

    // Параметры теста сохраняются в настройках печи (для следующего открытия
    // вкладки и после перезапуска программы).
    d.max_temp = cfg.maxTemp;
    d.pid_setpoint = cfg.setpoint;
    d.pid_hys = cfg.hys;
    d.pid_thp = cfg.thpSec;
    d.pid_tl = cfg.tlSec;
    d.pid_max_time_min = cfg.maxTimeSec / 60;
    d.pid_min_cycles = cfg.minCycles;
    d.pid_auto_cycles = cfg.autoCycles;
    d.pid_preheat_enabled = cfg.preheatEnabled;
    d.pid_preheat_temp = cfg.preheatTemp;
    d.pid_preheat_ramp_min = cfg.preheatRampMin;
    d.pid_preheat_hold_min = cfg.preheatHoldMin;
    if (!repo.update(d)) {
        error = "Не удалось сохранить параметры ПИД-теста в настройках печи.";
        return false;
    }

    int newNo = 0;
    if (!repo.incrementPidTestNo(deviceId, newNo) || newNo <= 0) {
        error = "Не удалось увеличить номер испытания в БД.";
        return false;
    }

    active_ = true;
    deviceId_ = deviceId;
    testNo_ = newNo;
    slot_ = (st.program >= 1 && st.program <= 3) ? st.program : 1;
    phase_ = Phase::Loading;
    cfg_ = cfg;
    deviceName_ = wxString::FromUTF8(d.name.c_str());
    analyzer_.reset();
    startedAt_ = wxDateTime::Now();
    runStartedAt_ = wxDateTime();
    startEpoch_ = nowEpoch();
    runStartEpoch_ = 0.0;
    lastFreshEpoch_ = 0.0;
    lastStamp_.clear();
    gapOpen_ = false;
    gapStartEpoch_ = 0.0;
    maxGapSec_ = 0.0;
    totalGapSec_ = 0.0;
    gapWarn_ = false;
    gapThresholdSec_ = std::max(300.0, 2.0 * d.recovery_sec);
    preheatStartEpoch_ = 0.0;
    preheatDeadlineEpoch_ = 0.0;
    preheatDurationSec_ = 0.0;
    commandDeadline_ = wxDateTime::Now() + wxTimeSpan::Seconds(75);

    PidTestRegistry::setActive(deviceId, testNo_,
        cfg_.preheatEnabled ? PidTestRegistry::Preheating : PidTestRegistry::Calibrating);

    EventLog::write(EventType::PidTestStarted,
        wxString::Format("Калибровка №%d, устройство %d (%s): старт калибровки ПИД; %s; версия %s",
                         testNo_, deviceId, deviceName_, configText(),
                         heatcontrol::kAppVersion),
        deviceId);

    // Двухшаговая программа (если включён прогрев): шаг 1 — выход на Tпрогр
    // с заданным временем и выдержкой; шаг 2 — уставка калибровки.
    // Без прогрева — прежняя одношаговая программа.
    DeviceCommand load;
    load.type = CommandType::LoadProgram;
    load.slot = slot_;
    load.t_scl = 0;            // H.min (значение времени в минутах)
    load.start_step = 1;
    if (cfg_.preheatEnabled) {
        Step pre;
        pre.number = 1;
        pre.temp = static_cast<int>(std::llround(cfg_.preheatTemp));
        pre.rate_min = cfg_.preheatRampMin;
        pre.hold_min = cfg_.preheatHoldMin;
        load.steps.push_back(pre);
    }
    Step s;
    s.number = cfg_.preheatEnabled ? 2 : 1;
    s.temp = static_cast<int>(cfg_.setpoint);
    s.rate_min = 0;
    s.hold_min = std::min(cfg_.maxTimeSec / 60, 1092);
    load.steps.push_back(s);
    devices_.sendCommand(deviceId, load);
    return true;
}

void PidTestController::abort(const wxString& reason, bool sendStop) {
    if (!active_) return;
    if (gapOpen_) {
        const double g = std::max(0.0, nowEpoch() - gapStartEpoch_);
        maxGapSec_ = std::max(maxGapSec_, g);
        totalGapSec_ += g;
        gapOpen_ = false;
    }

    wxString result = resultTitle(testNo_, deviceId_, deviceName_) + "\n";
    result += "ПРЕРВАН: " + reason + "\n";
    result += "Начало: " + startedAt_.Format("%d.%m.%Y %H:%M:%S") +
              "; длительность: " + fmtSeconds(elapsedSeconds()) + "\n";
    result += "Параметры: " + configText() + "\n";
    const auto& r = analyzer_ ? analyzer_->result() : pidtune::Result();
    result += wxString::Format("Полных циклов: всего %d, принято %d\n",
                               r.totalCompleted, static_cast<int>(r.accepted.size()));
    result += gapText() + "\n";

    wxString details = wxString::Format(
        "Тест №%d, устройство %d (%s): тест прерван — %s; %s; циклов всего=%d, принято=%d; %s; версия %s",
        testNo_, deviceId_, deviceName_, reason, configText(), r.totalCompleted,
        static_cast<int>(r.accepted.size()), gapText(), heatcontrol::kAppVersion);
    finish(EventType::PidInterrupted, details, result, sendStop);
}

void PidTestController::finish(EventType type, const wxString& details,
                               const wxString& resultText, bool sendStop) {
    if (!active_) return;
    const int dev = deviceId_;
    const int finishedTestNo = testNo_;
    // Оператора оповещаем только о штатном окончании теста: с рекомендацией
    // или без неё (истёк max_time). Прерванный вручную тест — действие самого
    // оператора, отдельный сигнал не нужен.
    if (type == EventType::PidRecommended || type == EventType::PidInsufficientData) {
        notice_.deviceId = dev;
        notice_.testNo = finishedTestNo;
        notice_.recommendation = (type == EventType::PidRecommended);
        noticePending_ = true;
    }
    PidTestRegistry::setActive(dev, 0);
    EventLog::write(type, details, dev);
    DeviceRepository repo(db_);
    if (!repo.setPidLastResult(dev, resultText.utf8_string()))
        EventLog::write(EventType::CommandError,
            wxString::Format("Устройство %d: не удалось сохранить результат ПИД-теста №%d: %s",
                             dev, testNo_, wxString::FromUTF8(repo.lastError().c_str())),
            dev);
    if (sendStop) sendStopCommand();

    active_ = false;
    phase_ = Phase::Idle;
    analyzer_.reset();
    deviceId_ = 0;
    testNo_ = 0;
    lastStamp_.clear();
    gapOpen_ = false;
}

bool PidTestController::takeFinishNotice(FinishNotice& out) {
    if (!noticePending_) return false;
    out = notice_;
    noticePending_ = false;
    notice_ = FinishNotice();
    return true;
}

void PidTestController::finishRecommended() {
    if (!active_ || !analyzer_) return;
    const auto& r = analyzer_->result();
    if (r.outcome != pidtune::Outcome::Recommended) return;
    const pidtune::Recommendation& rec = r.rec;
    if (gapOpen_) {
        const double g = std::max(0.0, nowEpoch() - gapStartEpoch_);
        maxGapSec_ = std::max(maxGapSec_, g);
        totalGapSec_ += g;
        gapOpen_ = false;
    }
    const wxDateTime now = wxDateTime::Now();
    wxString result = resultTitle(testNo_, deviceId_, deviceName_) + "\n";
    result += "Завершён: " + now.Format("%d.%m.%Y %H:%M:%S") +
              "; длительность: " + fmtSeconds(elapsedSeconds()) + "\n";
    if (cfg_.preheatEnabled && preheatDurationSec_ > 0.0)
        result += wxString::Format(
            "Предварительный прогрев: %s (цель %.0f °C, выход %d мин, выдержка %d мин)\n",
            fmtSeconds(preheatDurationSec_), cfg_.preheatTemp,
            cfg_.preheatRampMin, cfg_.preheatHoldMin);
    if (r.stabilityConfirmed) {
        result += wxString::Format(
            "Устойчивость последних 3 циклов подтверждена; в расчёт взято циклов: %d\n",
            rec.cyclesUsed);
    } else {
        result += wxString::Format(
            "ВНИМАНИЕ: критерии устойчивости последних 3 циклов НЕ выполнены — "
            "расчёт по явно заданному числу циклов (%d)\n", rec.cyclesUsed);
    }
    result += wxString::Format(
        "Измерено: Pu=%.1f с; a=%.2f °C; скважность=%.1f %%; Ku=%.4f\n",
        rec.pu, rec.amplitude, rec.dutyPct, rec.ku);
    result += wxString::Format(
        "РЕКОМЕНДАЦИЯ (Tyreus–Luyben PID):\n"
        "  Pb = %.3f °C\n"
        "  ti = %s (%d с)\n"
        "  td.ti = %.3f  (Td/Ti = %.4f)\n"
        "  Контрольно: Kc=%.4f; Ti=%.1f с; Td=%.2f с\n"
        "  P.nom = %.0f %%\n"
        "  i.min = %.0f %%  (абсолютный предел интеграла)\n"
        "  i.UPr = %.0f %%  (абсолютный предел интеграла)\n",
        rec.pb, fmtMinSec(rec.tiSec), static_cast<int>(std::llround(rec.tiSec)),
        rec.tdTi, rec.tdTi, rec.kc, rec.tiSec, rec.tdSec, rec.pNom, rec.iMin, rec.iUPr);
    result += "Параметры теста: " + configText() + "\n";
    if (rec.pollTooRare) {
        result += wxString::Format(
            "ВНИМАНИЕ: низкая частота опроса — мало отсчётов на период!\n"
            "  В среднем %.1f отсчёта на цикл (интервал опроса %.1f с, период %.1f с).\n"
            "  Шаг квантования скважности ~ %.1f п.п. — результат может быть неточен.\n",
            rec.samplesPerPeriod, rec.sampleIntervalSec, rec.pu,
            100.0 / std::max(1.0, rec.samplesPerPeriod));
        const double bestSamples = rec.pu / std::max(1, rec.recommendedPollSec);
        if (rec.sampleIntervalSec <= rec.recommendedPollSec + 0.25) {
            result += wxString::Format(
                "  Период опроса уже минимально возможный (1 с), он даёт %.1f отсчёта "
                "на период — интерпретируйте результат осторожно.\n",
                bestSamples);
        } else if (bestSamples < 20.0) {
            result += wxString::Format(
                "  Уменьшите период опроса до минимального 1 с: это даст около %.1f отсчёта "
                "на период, что всё ещё меньше 20 — точность останется ограниченной.\n",
                bestSamples);
        } else {
            result += wxString::Format(
                "  Уменьшите период опроса до %d с (нужно не менее 20 отсчётов на период).\n",
                rec.recommendedPollSec);
        }
    }
    result += gapText() + "\n";
    result += "Это начальная настройка. Введите значения вручную в ТРМ251, "
              "верните rEG.t=Pid и выполните проверочный прогон.\n";

    wxString details = wxString::Format(
        "Тест №%d, устройство %d (%s): рекомендация получена; %s; %s; циклов всего=%d, принято=%d; %s; версия %s",
        testNo_, deviceId_, deviceName_, configText(),
        makeMetricsText(&rec), r.totalCompleted,
        static_cast<int>(r.accepted.size()), gapText(), heatcontrol::kAppVersion);
    if (!r.stabilityConfirmed)
        details += "; ВНИМАНИЕ: устойчивость последних 3 циклов не подтверждена (ручное число циклов)";
    if (rec.pollTooRare) {
        const double bestSamples = rec.pu / std::max(1, rec.recommendedPollSec);
        wxString pollNote;
        if (rec.sampleIntervalSec <= rec.recommendedPollSec + 0.25) {
            pollNote = wxString("период опроса уже минимальный 1 с");
        } else if (bestSamples < 20.0) {
            pollNote = wxString::Format(
                "рекомендуется уменьшить период опроса до минимального 1 с, "
                "но даже он даст лишь %.1f отсч./период — точность ограничена",
                bestSamples);
        } else {
            pollNote = wxString::Format("рекомендуется уменьшить период опроса до %d с",
                                        rec.recommendedPollSec);
        }
        details += wxString::Format(
            "; ВНИМАНИЕ: редкий опрос — %.1f отсч./период, интервал %.1f с, период %.1f с; "
            "%s (нужно не менее 20 отсч./период)",
            rec.samplesPerPeriod, rec.sampleIntervalSec, rec.pu, pollNote);
    }
    finish(EventType::PidRecommended, details, result, true);
}

void PidTestController::finishNoRecommendation(const wxString& reason, bool sendStop) {
    if (!active_) return;
    if (gapOpen_) {
        const double g = std::max(0.0, nowEpoch() - gapStartEpoch_);
        maxGapSec_ = std::max(maxGapSec_, g);
        totalGapSec_ += g;
        gapOpen_ = false;
    }
    const auto& r = analyzer_ ? analyzer_->result() : pidtune::Result();
    const wxDateTime now = wxDateTime::Now();
    wxString result = resultTitle(testNo_, deviceId_, deviceName_) + "\n";
    result += "Завершён без рекомендации: " + reason + "\n";
    result += "Завершён: " + now.Format("%d.%m.%Y %H:%M:%S") +
              "; длительность: " + fmtSeconds(elapsedSeconds()) + "\n";
    if (cfg_.preheatEnabled && preheatDurationSec_ > 0.0)
        result += wxString::Format(
            "Предварительный прогрев: %s (цель %.0f °C, выход %d мин, выдержка %d мин)\n",
            fmtSeconds(preheatDurationSec_), cfg_.preheatTemp,
            cfg_.preheatRampMin, cfg_.preheatHoldMin);
    result += wxString::Format("Полных циклов: всего %d, принято %d (минимум %d)\n",
                               r.totalCompleted, static_cast<int>(r.accepted.size()),
                               cfg_.minCycles);
    if (!r.accepted.empty()) {
        const auto& c = r.accepted.back();
        result += wxString::Format("Последний цикл: P=%.1f с; a=%.2f °C; скважность=%.1f %%\n",
                                   c.period, c.amplitude, c.dutyPct);
    }
    result += "Параметры теста: " + configText() + "\n";
    result += gapText() + "\n";
    result += "Рекомендация не выдана. Проверьте настройки и повторите тест.\n";

    wxString details = wxString::Format(
        "Тест №%d, устройство %d (%s): без рекомендации — %s; %s; циклов всего=%d, принято=%d; %s; версия %s",
        testNo_, deviceId_, deviceName_, reason, configText(), r.totalCompleted,
        static_cast<int>(r.accepted.size()), gapText(), heatcontrol::kAppVersion);
    finish(EventType::PidInsufficientData, details, result, sendStop);
}

void PidTestController::stopByUser(int deviceId) {
    if (!active_ || deviceId != deviceId_) return;
    const wxString reason = (phase_ == Phase::Running)
        ? wxString("остановлено оператором")
        : (phase_ == Phase::Preheating
               ? wxString("остановлено оператором во время предварительного прогрева")
               : wxString("остановлено оператором до запуска"));
    abort(reason, true);
}

void PidTestController::abortAll(const wxString& reason, bool sendStop) {
    if (!active_) return;
    abort(reason, sendStop);
}

bool PidTestController::onCommandResult(const CommandResult& res) {
    if (!active_ || res.deviceId != deviceId_) return false;

    const wxString msg = wxString::FromUTF8(res.message.c_str());
    if (phase_ == Phase::Loading && res.type == CommandType::LoadProgram) {
        if (!res.success) {
            abort("ошибка загрузки тестовой программы: " + msg, false);
            return true;
        }
        phase_ = Phase::Starting;
        commandDeadline_ = wxDateTime::Now() + wxTimeSpan::Seconds(75);
        DeviceCommand startCmd;
        startCmd.type = CommandType::Start;
        startCmd.slot = slot_;
        startCmd.start_step = 1;
        devices_.sendCommand(deviceId_, startCmd);
        return true;
    }

    if (phase_ == Phase::Starting && res.type == CommandType::Start) {
        if (!res.success) {
            abort("ошибка запуска тестовой программы: " + msg, false);
            return true;
        }
        if (cfg_.preheatEnabled) {
            phase_ = Phase::Preheating;
            preheatStartEpoch_ = nowEpoch();
            preheatDeadlineEpoch_ = preheatStartEpoch_ +
                (cfg_.preheatRampMin + cfg_.preheatHoldMin) * 60.0 + 300.0;
            preheatDurationSec_ = 0.0;
            lastFreshEpoch_ = preheatStartEpoch_;
            lastStamp_ = devices_.getState(deviceId_).lastUpdate;
            gapOpen_ = false;
            gapStartEpoch_ = 0.0;
            gapWarn_ = false;
            maxGapSec_ = 0.0;
            totalGapSec_ = 0.0;
            analyzer_.reset();
            PidTestRegistry::setActive(deviceId_, testNo_, PidTestRegistry::Preheating);
            return true;
        }
        beginCalibrationPhase();
        return true;
    }

    return false;
}

void PidTestController::beginCalibrationPhase() {
    if (!active_) return;
    phase_ = Phase::Running;
    runStartedAt_ = wxDateTime::Now();
    runStartEpoch_ = nowEpoch();
    if (preheatStartEpoch_ > 0.0)
        preheatDurationSec_ = std::max(0.0, runStartEpoch_ - preheatStartEpoch_);
    lastFreshEpoch_ = runStartEpoch_;
    lastStamp_ = devices_.getState(deviceId_).lastUpdate;
    gapOpen_ = false;
    gapStartEpoch_ = 0.0;
    gapWarn_ = false;
    maxGapSec_ = 0.0;
    totalGapSec_ = 0.0;
    analyzer_.reset(new pidtune::Analyzer(cfg_));
    PidTestRegistry::setActive(deviceId_, testNo_, PidTestRegistry::Calibrating);
}

void PidTestController::onState(const DeviceState& st) {
    if (!active_ || st.id != deviceId_) return;
    if (phase_ != Phase::Running && phase_ != Phase::Preheating) return;

    if (!st.connected) {
        if (!gapOpen_) {
            gapOpen_ = true;
            gapStartEpoch_ = lastFreshEpoch_ > 0.0 ? lastFreshEpoch_
                : (runStartEpoch_ > 0.0 ? runStartEpoch_ : preheatStartEpoch_);
        }
        return;
    }

    // Одинаковая метка времени — это повтор состояния после команды, а не
    // новый результат опроса. Не подменяем им выборку и не закрываем пропуск.
    if (!lastStamp_.empty() && st.lastUpdate == lastStamp_) return;

    const double sampleEpoch = parseStamp(st.lastUpdate);
    if (sampleEpoch <= 0.0) return;   // нет корректного времени опроса
    if (sampleEpoch < lastFreshEpoch_ - 1.0 && lastFreshEpoch_ > 0.0) return; // старое

    const double now = nowEpoch();
    if (gapOpen_) {
        const double g = std::max(0.0, now - gapStartEpoch_);
        maxGapSec_ = std::max(maxGapSec_, g);
        totalGapSec_ += g;
        gapOpen_ = false;
        if (g > gapThresholdSec_ + 1e-9) gapWarn_ = true;
    }
    lastFreshEpoch_ = now;
    lastStamp_ = st.lastUpdate;

    // ---- Аварийные признаки (наблюдаемые) ----
    if (st.output != 0 && st.output != 1000) {
        abort(wxString::Format("наблюдён output=%.1f %% (допустимы только 0 или 100 %%) — немедленное прерывание",
                               st.output / 10.0), true);
        return;
    }
    if (st.mode != 1) {
        if (st.mode == 3) {
            finishNoRecommendation("программа прибора завершилась (сработал страховочный таймер выдержки)", false);
        } else if (st.mode == 0) {
            abort("устройство остановлено (ручной Стоп или внешняя команда)", false);
        } else if (st.mode == 2) {
            abort("авария прибора (mode=2)", true);
        } else {
            abort(wxString::Format("прибор вышел из режима «Работа» (mode=%d)", st.mode), true);
        }
        return;
    }
    if (st.program != slot_) {
        abort(wxString::Format("изменена программа прибора: ПРГ %d вместо ПРГ %d", st.program, slot_), true);
        return;
    }
    if (phase_ == Phase::Preheating && st.step == 2) {
        // Прибор сам перешёл на шаг 2 после выдержки нагрева.
        // Только с этого момента начинает работать анализатор циклов.
        beginCalibrationPhase();
    }
    if (phase_ == Phase::Preheating) {
        if (st.step != 1) {
            abort(wxString::Format("изменён текущий шаг программы: %d вместо шага 1 (прогрев)", st.step), true);
            return;
        }
        if (st.has_target_setpoint && std::fabs(st.target_setpoint - cfg_.preheatTemp) > 0.51) {
            abort(wxString::Format("изменена уставка прогрева: %.1f °C вместо %.1f °C",
                                   st.target_setpoint, cfg_.preheatTemp), true);
            return;
        }
    } else {
        const int expectedStep = cfg_.preheatEnabled ? 2 : 1;
        if (st.step != expectedStep) {
            abort(wxString::Format("изменён текущий шаг программы: %d вместо %d", st.step, expectedStep), true);
            return;
        }
        if (st.has_target_setpoint && std::fabs(st.target_setpoint - cfg_.setpoint) > 0.51) {
            abort(wxString::Format("изменена уставка: %.1f °C вместо %.1f °C",
                                   st.target_setpoint, cfg_.setpoint), true);
            return;
        }
    }
    if (!std::isfinite(st.temperature)) {
        abort("температура недостоверна (не число)", true);
        return;
    }
    if (st.temperature > cfg_.maxTemp) {
        abort(wxString::Format("температура %.1f °C превысила защитный предел max_temp=%.1f °C",
                               st.temperature, cfg_.maxTemp), true);
        return;
    }
    if (!st.error.empty()) {
        const wxString err = wxString::FromUTF8(st.error.c_str());
        // Ошибка чтения шагов — не авария датчика; остальные сообщения прибора
        // считаем признаком неисправности и прерываем тест.
        if (!err.Contains("не прочитаны")) {
            abort("прибор сообщает неисправность: " + err, true);
            return;
        }
    }

    if (phase_ == Phase::Preheating) return;
    analyzer_->addSample(sampleEpoch, st.temperature, st.output);
    const auto& r = analyzer_->result();
    if (r.outcome == pidtune::Outcome::Recommended) {
        finishRecommended();
    } else if (r.outcome == pidtune::Outcome::FinishedNoRecommendation) {
        wxString reason = "нестабильные циклы (5 полных циклов, критерии устойчивости не выполнены)";
        if (r.reason == pidtune::NoRecommendationReason::AmplitudeTooSmall)
            reason = "амплитуда колебаний не больше половины гистерезиса — расчёт Ku невозможен";
        else if (r.reason == pidtune::NoRecommendationReason::OutOfRange)
            reason = "расчётные параметры вне допустимого диапазона ТРМ251";
        finishNoRecommendation(reason, true);
    }
}

void PidTestController::tick() {
    if (!active_) return;
    const wxDateTime now = wxDateTime::Now();

    if (phase_ == Phase::Loading || phase_ == Phase::Starting) {
        if (now > commandDeadline_) {
            abort(phase_ == Phase::Loading
                      ? "прибор не ответил на загрузку тестовой программы"
                      : "прибор не ответил на запуск программы",
                  phase_ == Phase::Starting);
        }
        return;
    }

    if (phase_ == Phase::Preheating) {
        if (preheatDeadlineEpoch_ > 0.0 && nowEpoch() > preheatDeadlineEpoch_) {
            abort("истёк тайм-аут предварительного прогрева — прибор не перешёл "
                  "к шагу калибровки", true);
        }
        return;
    }
    if (phase_ != Phase::Running) return;
    if (nowEpoch() - runStartEpoch_ > cfg_.maxTimeSec) {
        const DeviceState cur = devices_.getState(deviceId_);
        wxString reason = cfg_.autoCycles
            ? wxString("истекло максимальное время теста — устойчивость не подтверждена "
                       "(автоматический выбор числа циклов)")
            : wxString("истекло максимальное время теста");
        const bool canStop = cur.connected;
        if (!canStop)
            reason += "; связи нет — команда останова не отправлена, прибор должен завершить шаг по своей выдержке";
        finishNoRecommendation(reason, canStop);
    }
}

PidTestController::Snapshot PidTestController::snapshot(int deviceId) const {
    Snapshot s;
    s.active = active_ && deviceId_ == deviceId;
    s.thisDevice = s.active;
    if (!active_) {
        s.liveText = "Калибровка ПИД не выполняется.";
        return s;
    }
    if (deviceId != deviceId_) {
        s.liveText = wxString::Format("Сейчас выполняется калибровка ПИД на другой печи (печь %d, калибровка №%d).",
                                      deviceId_, testNo_);
        return s;
    }

    const wxString title = wxString::Format("Калибровка ПИД №%d (печь %d): ", testNo_, deviceId_);
    if (phase_ == Phase::Loading) {
        s.liveText = title + wxString::Format(
            "загрузка %s программы в ПРГ %d…",
            cfg_.preheatEnabled ? "двухшаговой" : "одношаговой", slot_);
        return s;
    }
    if (phase_ == Phase::Starting) {
        s.liveText = title + "запуск программы…";
        return s;
    }
    if (phase_ == Phase::Preheating) {
        const DeviceState cur = devices_.getState(deviceId_);
        wxString t = title + "ПРОГРЕВ (шаг 1 из 2)";
        t += wxString::Format(
            "\nЦель прогрева: %.0f °C; время выхода: %d мин; выдержка: %d мин",
            cfg_.preheatTemp, cfg_.preheatRampMin, cfg_.preheatHoldMin);
        if (cur.connected) {
            t += wxString::Format("\nСейчас: %.1f °C", cur.temperature);
            if (cur.has_target_setpoint)
                t += wxString::Format("; целевая уставка шага: %.1f °C", cur.target_setpoint);
            if (cur.has_setpoint)
                t += wxString::Format("; мгновенная уставка: %.1f °C", cur.setpoint);
        }
        t += wxString::Format("\nПрошло с запуска: %s", fmtSeconds(elapsedSeconds()));
        t += "\nПосле прогрева автоматически начнётся калибровка ПИД (шаг 2).";
        s.liveText = t;
        return s;
    }

    const auto& r = analyzer_ ? analyzer_->result() : pidtune::Result();
    const int accepted = static_cast<int>(r.accepted.size());
    wxString t = title;
    const double testElapsed = runStartEpoch_ > 0.0
        ? std::max(0.0, nowEpoch() - runStartEpoch_) : 0.0;
    t += wxString::Format("КАЛИБРОВКА (шаг 2)  %s / %s", fmtSeconds(testElapsed),
                          fmtSeconds(static_cast<double>(cfg_.maxTimeSec)));
    if (cfg_.autoCycles)
        t += wxString::Format("\nПолных циклов: всего %d, принято %d "
                              "(автоматически: до устойчивости последних 3, предел max_time)",
                              r.totalCompleted, accepted);
    else
        t += wxString::Format("\nПолных циклов: всего %d, принято %d (вручную: %d)",
                              r.totalCompleted, accepted, cfg_.minCycles);
    if (!r.accepted.empty()) {
        const auto& c = r.accepted.back();
        t += wxString::Format("\nПоследний цикл: P=%.1f с, a=%.2f °C, скважность=%.1f %%",
                              c.period, c.amplitude, c.dutyPct);
        double ps = 0, as = 0, ds = 0;
        if (accepted >= 3 && analyzer_->lastThreeStable(&ps, &as, &ds)) {
            t += wxString::Format("\nПоследние 3 цикла устойчивы: разброс периода %.1f %%, амплитуды %.2f °C, скважности %.1f п.п.",
                                  ps, as, ds);
        } else if (accepted >= 3) {
            t += wxString::Format("\nПоследние 3 цикла: разброс периода %.1f %%, амплитуды %.2f °C, скважности %.1f п.п.",
                                  ps, as, ds);
        }
    }
    t += "\n" + gapText();
    s.liveText = t;
    return s;
}
