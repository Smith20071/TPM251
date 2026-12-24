#pragma once

#include <wx/datetime.h>
#include <wx/string.h>
#include <memory>
#include <string>

#include "data/Database.h"
#include "modbus/DeviceEvents.h"
#include "modbus/DeviceManager.h"
#include "modbus/DeviceState.h"
#include "services/EventLog.h"
#include "services/PidTuner.h"

// ============================================================
//  Активный ПИД-тест одной печи (relay feedback через CPr ТРМ251).
//
//  Живёт в UI-потоке MainFrame: получает копии состояний и результатов
//  команд, сам отправляет LoadProgram/Start/Stop в DeviceManager.
//  Вся обработка — в UI-потоке, поэтому внутри нет своих мьютексов.
// ============================================================
class PidTestController {
public:
    PidTestController(Database& db, DeviceManager& devices);
    ~PidTestController();

    // Старт теста: проверяет состояние печи, увеличивает pid_test_no,
    // записывает одношаговую программу в текущий слот и запускает её.
    // В cfg.setpoint подставляется целая уставка (шаг прибора — целые °C).
    bool start(int deviceId, pidtune::Config cfg, wxString& error);

    // Кнопка «Остановить тест» / смена слота и т.п.
    void stopByUser(int deviceId);

    // Аварийно завершить активный тест (например, при перезапуске каналов).
    void abortAll(const wxString& reason, bool sendStop);

    // Из MainFrame::onDeviceState (уже в UI-потоке).
    void onState(const DeviceState& st);
    // Из MainFrame::onDeviceCommandResult. true — результат относится к тесту
    // (общая обработка/показ ошибки не нужны).
    bool onCommandResult(const CommandResult& res);
    // Раз в секунду из таймера MainFrame: max_time и таймауты команд.
    void tick();

    bool isActive() const { return active_; }
    bool isActiveFor(int deviceId) const { return active_ && deviceId_ == deviceId; }
    int activeDeviceId() const { return active_ ? deviceId_ : 0; }
    int activeTestNo() const { return active_ ? testNo_ : 0; }

    // Событие окончания теста для звукового/визуального оповещения оператора.
    // Забирается из MainFrame в UI-потоке; для PidInterrupted не выставляется.
    struct FinishNotice {
        int deviceId = 0;
        int testNo = 0;
        bool recommendation = false;
    };
    bool takeFinishNotice(FinishNotice& out);

    struct Snapshot {
        bool active = false;
        bool thisDevice = false;
        wxString liveText;
    };
    Snapshot snapshot(int deviceId) const;

private:
    enum class Phase { Idle, Loading, Starting, Preheating, Running };

    void finish(EventType type, const wxString& details, const wxString& resultText,
                bool sendStop);
    void abort(const wxString& reason, bool sendStop);
    void finishRecommended();
    void finishNoRecommendation(const wxString& reason, bool sendStop);
    void beginCalibrationPhase();
    void sendStopCommand();
    wxString configText() const;
    wxString gapText() const;
    wxString makeMetricsText(const pidtune::Recommendation* rec) const;
    double nowEpoch() const;
    double elapsedSeconds() const;

    Database&      db_;
    DeviceManager& devices_;

    bool   active_ = false;
    int    deviceId_ = 0;
    int    testNo_ = 0;
    int    slot_ = 1;
    Phase  phase_ = Phase::Idle;
    pidtune::Config cfg_;
    wxString deviceName_;
    std::unique_ptr<pidtune::Analyzer> analyzer_;

    wxDateTime startedAt_;
    wxDateTime runStartedAt_;
    wxDateTime commandDeadline_;
    double startEpoch_ = 0.0;
    double runStartEpoch_ = 0.0;
    double lastFreshEpoch_ = 0.0;
    std::string lastStamp_;

    // Пропуски связи (только во время Running)
    bool   gapOpen_ = false;
    double gapStartEpoch_ = 0.0;
    double maxGapSec_ = 0.0;
    double totalGapSec_ = 0.0;
    double gapThresholdSec_ = 300.0;
    bool   gapWarn_ = false;

    // Предварительный прогрев (шаг 1 двухшаговой программы)
    double preheatStartEpoch_ = 0.0;
    double preheatDeadlineEpoch_ = 0.0;
    double preheatDurationSec_ = 0.0;

    bool         noticePending_ = false;
    FinishNotice notice_;
};
