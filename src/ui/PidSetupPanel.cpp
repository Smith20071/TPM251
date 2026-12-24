#include "ui/PidSetupPanel.h"
#include "ui/LogDialog.h"
#include "data/Database.h"
#include "data/DeviceRepository.h"
#include "modbus/DeviceManager.h"
#include "services/PidTestController.h"
#include "utils/Logger.h"
#include "utils/HelpManager.h"

#include <algorithm>
#include <cmath>

namespace {
const wxColour kWarnColour(190, 40, 0);
}

PidSetupPanel::PidSetupPanel(wxWindow* parent, int deviceId,
                             PidTestController* controller,
                             DeviceManager* devices,
                             Database* db)
    : wxPanel(parent, wxID_ANY)
    , deviceId_(deviceId)
    , controller_(controller)
    , devices_(devices)
    , db_(db)
{
    createControls();
    loadFromDevice();
    loadResultFromDb();
    timer_.SetOwner(this);
    Bind(wxEVT_TIMER, &PidSetupPanel::onTimer, this, timer_.GetId());
    timer_.Start(1000);
    refreshDynamic();
}

void PidSetupPanel::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxStaticText* title = new wxStaticText(this, wxID_ANY,
        "Калибровка ПИД по автоколебаниям (relay feedback)");
    wxFont tf = title->GetFont();
    tf.SetWeight(wxFONTWEIGHT_BOLD);
    title->SetFont(tf);
    v->Add(title, 0, wxLEFT | wxRIGHT | wxTOP, 8);

    wxFlexGridSizer* grid = new wxFlexGridSizer(2, 6, 10);
    grid->AddGrowableCol(1, 1);

    auto addRow = [&](const wxString& label, wxWindow* ctrl) {
        grid->Add(new wxStaticText(this, wxID_ANY, label),
                  0, wxALIGN_CENTER_VERTICAL);
        grid->Add(ctrl, 1, wxEXPAND);
    };

    spSetpoint_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 0, 1250, 0);
    spSetpoint_->SetToolTip("Рабочая уставка теста, °C (целые). Должна быть не выше max_temp.");
    addRow("Уставка теста, °C:", spSetpoint_);

    spHys_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 0.1, 100.0, 1.0, 0.5);
    spHys_->SetDigits(1);
    spHys_->SetToolTip("HYS.C прибора — полная ширина гистерезиса, °C; заводское значение 1 °C. "
                       "Переключение в CPr происходит при отклонении ±HYS.C/2. "
                       "Значение должно совпадать с заданным на панели прибора.");
    addRow("Гистерезис HYS.C, °C:", spHys_);

    spMaxTemp_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 0, 1300, 0);
    spMaxTemp_->SetToolTip("Защитный предел температуры, °C. Без заданного max_temp "
                           "ПИД-тест не запускается. Например, уставка 400 °C — "
                           "max_temp 450…500 °C.");
    addRow("Защитный предел max_temp, °C:", spMaxTemp_);

    spMaxTime_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 10, 1440, 240);
    spMaxTime_->SetToolTip("Максимальное время теста, минут (10…1440). "
                           "По умолчанию 240 = 4 часа. В прибор пишется как "
                           "время выдержки шага (не более 1092 мин — предел ТРМ251).");
    addRow("Максимальное время теста, мин:", spMaxTime_);

    spMinCycles_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 3, 5, 3);
    spMinCycles_->SetToolTip("Сколько полных циклов использовать, если галочка "
                             "«Автоматически» снята: 3..5. После них считается "
                             "рекомендация (по всем этим циклам). Первый переходный "
                             "цикл пропускается. При включённой автоматике число "
                             "циклов не используется: программа сама продолжает до "
                             "устойчивости последних трёх, но не дольше max_time.");
    addRow("Полных циклов (вручную):", spMinCycles_);

    autoCyclesCheck_ = new wxCheckBox(this, wxID_ANY,
        "Автоматически — решать по устойчивости");
    autoCyclesCheck_->SetValue(true);
    autoCyclesCheck_->SetToolTip("Включено: программа сама решает, когда циклов "
                                 "достаточно — после каждого цикла проверяет "
                                 "устойчивость последних трёх (разброс периода не более 10 %, "
                                 "амплитуды не более max(10 %, 0.5 °C), скважности не более 5 п.п.) "
                                 "и продолжает до устойчивости или max_time. "
                                 "Выключено: ждём указанное вручную число полных "
                                 "циклов (3..5) и считаем рекомендацию по ним; если "
                                 "устойчивость последних трёх не подтверждена, в "
                                 "результате и журнале будет предупреждение.");
    addRow("Режим числа циклов:", autoCyclesCheck_);

    spThp_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 1.0, 81.0, 1.0, 0.5);
    spThp_->SetDigits(2);
    spThp_->SetToolTip("tHP — период следования ШИМ-импульсов, с. Для SSR рекомендуется 1 с. "
                       "В тесте CPr параметр не участвует; сохраняется для будущего PID.");
    addRow("tHP (для будущего PID), с:", spThp_);

    spTl_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(120, -1), wxSP_ARROW_KEYS, 0.05, 0.5, 0.05, 0.01);
    spTl_->SetDigits(3);
    spTl_->SetToolTip("t.L — минимальная длительность ШИМ-импульса, с. Для SSR 0.05 с; "
                      "если паспорт SSR требует больше — увеличьте, но не выше 0.5 с. "
                      "В тесте CPr параметр не участвует.");
    addRow("t.L (минимальный импульс), с:", spTl_);

    v->Add(grid, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    // Предварительный прогрев: компактная строка, чтобы вкладка помещалась
    // в прежний размер диалога. Все три поля — шаг 1 двухшаговой программы.
    wxBoxSizer* preheatRow = new wxBoxSizer(wxHORIZONTAL);
    preheatCheck_ = new wxCheckBox(this, wxID_ANY, "Предварительный прогрев:");
    preheatCheck_->SetValue(true);
    preheatCheck_->SetToolTip("Шаг 1 перед калибровкой: выйти на температуру прогрева "
        "за указанное время, выдержать и затем автоматически перейти к шагу 2 — калибровке. "
        "По умолчанию включён. Текущая температура печи не должна быть выше температуры прогрева.");
    preheatRow->Add(preheatCheck_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    preheatRow->Add(new wxStaticText(this, wxID_ANY, "T, °C:"), 0,
                    wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
    spPreheatTemp_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 0, 1250, 0);
    spPreheatTemp_->SetToolTip("Температура прогрева, °C (целые). По умолчанию 90 % уставки "
        "калибровки; можно ввести своё значение. Должна быть ниже уставки калибровки.");
    preheatRow->Add(spPreheatTemp_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    preheatRow->Add(new wxStaticText(this, wxID_ANY, "Выход, мин:"), 0,
                    wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
    spPreheatRamp_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(55, -1), wxSP_ARROW_KEYS, 1, 1092, 30);
    spPreheatRamp_->SetToolTip("Время выхода на температуру прогрева, целые минуты (1…1092). "
        "Защита футеровки от теплового удара.");
    preheatRow->Add(spPreheatRamp_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    preheatRow->Add(new wxStaticText(this, wxID_ANY, "Выдержка, мин:"), 0,
                    wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
    spPreheatHold_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(55, -1), wxSP_ARROW_KEYS, 1, 1092, 15);
    spPreheatHold_->SetToolTip("Выдержка при температуре прогрева, целые минуты (1…1092). "
        "Отсчёт начинается с момента достижения температуры прогрева. "
        "Для прогрева массивной футеровки 1 мин мало — нужны десятки минут.");
    preheatRow->Add(spPreheatHold_, 0, wxALIGN_CENTER_VERTICAL);
    v->Add(preheatRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    info_ = new wxStaticText(this, wxID_ANY,
        "На панели ТРМ251: rEG.t=CPr, P.StP=0, P.min=0, dEL=0, HoLd=0, "
        "HYS.C — как в поле выше, max_temp.\n"
        "tHP/t.L в CPr не участвуют. ПРГ заменяется: прогрев + калибровка (или одна калибровка).");
    info_->SetForegroundColour(wxColour(80, 80, 80));
    v->Add(info_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
    wxStaticText* closeWarn = new wxStaticText(this, wxID_ANY,
        "ВНИМАНИЕ: во время прогрева и калибровки не закрывайте HeatControl и не запускайте обновление!");
    {
        wxFont wf = closeWarn->GetFont();
        wf.SetWeight(wxFONTWEIGHT_BOLD);
        closeWarn->SetFont(wf);
        closeWarn->SetForegroundColour(wxColour(190, 40, 0));
    }
    v->Add(closeWarn, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    wxBoxSizer* btnRow = new wxBoxSizer(wxHORIZONTAL);
    btnStart_ = new wxButton(this, wxID_ANY, "Запустить калибровку…");
    btnStop_  = new wxButton(this, wxID_ANY, "Остановить калибровку");
    btnLog_   = new wxButton(this, wxID_ANY, "Журнал ПИД…");
    wxButton* btnHelp = new wxButton(this, wxID_ANY, "Справка");
    btnRow->Add(btnStart_, 0, wxRIGHT, 6);
    btnRow->Add(btnStop_, 0, wxRIGHT, 6);
    btnRow->Add(btnLog_, 0, wxRIGHT, 6);
    btnRow->AddStretchSpacer();
    btnRow->Add(btnHelp, 0);
    v->Add(btnRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    v->Add(new wxStaticText(this, wxID_ANY, "Текущее состояние теста:"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);
    live_ = new wxTextCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(-1, 68),
        wxTE_MULTILINE | wxTE_READONLY | wxTE_BESTWRAP | wxBORDER_SIMPLE);
    live_->SetBackgroundColour(wxColour(245, 245, 250));
    v->Add(live_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    v->Add(new wxStaticText(this, wxID_ANY, "Последний результат:"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);
    result_ = new wxTextCtrl(this, wxID_ANY, wxEmptyString,
        wxDefaultPosition, wxSize(-1, 130),
        wxTE_MULTILINE | wxTE_READONLY | wxTE_BESTWRAP | wxBORDER_SIMPLE);
    result_->SetToolTip("Полный текст последнего завершённого или прерванного ПИД-теста. "
                        "Ищите также в журнале: группа «ПИД».");
    v->Add(result_, 1, wxEXPAND | wxALL, 8);

    SetSizer(v);

    btnStart_->Bind(wxEVT_BUTTON, &PidSetupPanel::onStart, this);
    btnStop_->Bind(wxEVT_BUTTON, &PidSetupPanel::onStop, this);
    btnLog_->Bind(wxEVT_BUTTON, &PidSetupPanel::onLog, this);
    btnHelp->Bind(wxEVT_BUTTON, &PidSetupPanel::onHelp, this);
    autoCyclesCheck_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& ev) {
        refreshDynamic();
        ev.Skip();
    });
    preheatCheck_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& ev) {
        refreshDynamic();
        ev.Skip();
    });
    spPreheatTemp_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent& ev) {
        if (!loading_) preheatTempAuto_ = false;
        ev.Skip();
    });
    spSetpoint_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent& ev) {
        // Пока пользователь не редактировал температуру прогрева вручную,
        // она следует за уставкой как 90 %.
        if (!loading_ && preheatTempAuto_)
            spPreheatTemp_->SetValue(std::max(1, static_cast<int>(
                std::llround(spSetpoint_->GetValue() * 0.9))));
        ev.Skip();
    });
}

void PidSetupPanel::loadFromDevice() {
    if (!db_ || deviceId_ < 1) return;
    DeviceRepository repo(*db_);
    Device d;
    if (!repo.getById(deviceId_, d)) return;
    loading_ = true;
    spSetpoint_->SetValue(static_cast<int>(std::llround(d.pid_setpoint)));
    spHys_->SetValue(d.pid_hys > 0.0 ? d.pid_hys : 1.0);
    spMaxTemp_->SetValue(static_cast<int>(std::llround(d.max_temp)));
    spMaxTime_->SetValue(d.pid_max_time_min >= 10 ? d.pid_max_time_min : 240);
    spMinCycles_->SetValue(d.pid_min_cycles >= 3 && d.pid_min_cycles <= 5
                               ? d.pid_min_cycles : 3);
    autoCyclesCheck_->SetValue(d.pid_auto_cycles);
    preheatCheck_->SetValue(d.pid_preheat_enabled);
    if (d.pid_preheat_temp > 0.0) {
        spPreheatTemp_->SetValue(static_cast<int>(std::llround(d.pid_preheat_temp)));
        preheatTempAuto_ = false;
    } else {
        spPreheatTemp_->SetValue(std::max(1, static_cast<int>(
            std::llround(d.pid_setpoint * 0.9))));
        preheatTempAuto_ = true;
    }
    spPreheatRamp_->SetValue(d.pid_preheat_ramp_min >= 1 && d.pid_preheat_ramp_min <= 1092
                                 ? d.pid_preheat_ramp_min : 30);
    spPreheatHold_->SetValue(d.pid_preheat_hold_min >= 1 && d.pid_preheat_hold_min <= 1092
                                 ? d.pid_preheat_hold_min : 15);
    spThp_->SetValue(d.pid_thp > 0.0 ? d.pid_thp : 1.0);
    spTl_->SetValue(d.pid_tl > 0.0 ? d.pid_tl : 0.05);
    loading_ = false;
}

void PidSetupPanel::loadResultFromDb() {
    if (!db_ || deviceId_ < 1 || !result_) return;
    DeviceRepository repo(*db_);
    Device d;
    if (repo.getById(deviceId_, d))
        result_->SetValue(wxString::FromUTF8(d.pid_last_result.c_str()));
}

void PidSetupPanel::applyToDevice(Device& d) const {
    if (!spSetpoint_) return;
    d.pid_setpoint = spSetpoint_->GetValue();
    d.pid_hys = spHys_->GetValue();
    d.max_temp = spMaxTemp_->GetValue();
    d.pid_max_time_min = spMaxTime_->GetValue();
    d.pid_min_cycles = spMinCycles_->GetValue();
    d.pid_auto_cycles = autoCyclesCheck_->GetValue();
    d.pid_preheat_enabled = preheatCheck_->GetValue();
    d.pid_preheat_temp = spPreheatTemp_->GetValue();
    d.pid_preheat_ramp_min = spPreheatRamp_->GetValue();
    d.pid_preheat_hold_min = spPreheatHold_->GetValue();
    d.pid_thp = spThp_->GetValue();
    d.pid_tl = spTl_->GetValue();
}

bool PidSetupPanel::readConfig(pidtune::Config& cfg, wxString& error) const {
    cfg = pidtune::Config();
    cfg.setpoint = spSetpoint_->GetValue();
    cfg.hys = spHys_->GetValue();
    cfg.maxTemp = spMaxTemp_->GetValue();
    cfg.maxTimeSec = spMaxTime_->GetValue() * 60;
    cfg.minCycles = spMinCycles_->GetValue();
    cfg.autoCycles = autoCyclesCheck_->GetValue();
    cfg.preheatEnabled = preheatCheck_->GetValue();
    cfg.preheatTemp = spPreheatTemp_->GetValue();
    cfg.preheatRampMin = spPreheatRamp_->GetValue();
    cfg.preheatHoldMin = spPreheatHold_->GetValue();
    cfg.thpSec = spThp_->GetValue();
    cfg.tlSec = spTl_->GetValue();

    if (!(cfg.setpoint > 0.0)) {
        error = "Укажите уставку теста — рабочую температуру печи, °C.";
        return false;
    }
    if (!(cfg.maxTemp > 0.0)) {
        error = "Укажите защитный предел max_temp, °C. Без него тест не запускается.";
        return false;
    }
    if (cfg.setpoint > cfg.maxTemp) {
        error = "Уставка теста не может быть выше защитного предела max_temp.";
        return false;
    }
    if (!(cfg.hys > 0.0)) {
        error = "Гистерезис HYS.C должен быть больше 0 °C.";
        return false;
    }
    if (cfg.maxTemp - cfg.setpoint < cfg.hys) {
        error = wxString::Format(
            "Запас до max_temp слишком мал: при гистерезисе %.1f °C колебания "
            "сразу превысят предел. Увеличьте max_temp или уменьшите HYS.C.",
            cfg.hys);
        return false;
    }
    if (cfg.preheatEnabled) {
        if (!(cfg.preheatTemp > 0.0)) {
            error = "Укажите температуру предварительного прогрева, °C.";
            return false;
        }
        if (!(cfg.preheatTemp < cfg.setpoint)) {
            error = "Температура прогрева должна быть ниже уставки калибровки.";
            return false;
        }
        if (cfg.preheatRampMin < 1 || cfg.preheatRampMin > 1092 ||
            cfg.preheatHoldMin < 1 || cfg.preheatHoldMin > 1092) {
            error = "Время выхода и выдержка прогрева должны быть от 1 до 1092 минут.";
            return false;
        }
    }
    if (!(cfg.thpSec >= 1.0 && cfg.thpSec <= 81.0)) {
        error = "tHP должен быть в диапазоне 1…81 с.";
        return false;
    }
    if (!(cfg.tlSec >= 0.05 && cfg.tlSec <= 0.5)) {
        error = "t.L должен быть в диапазоне 0.05…0.5 с.";
        return false;
    }
    return true;
}

void PidSetupPanel::onStart(wxCommandEvent&) {
    if (!controller_ || !devices_ || !db_) return;
    pidtune::Config cfg;
    wxString err;
    if (!readConfig(cfg, err)) {
        wxMessageBox(err, "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }
    if (controller_->isActive()) {
        wxMessageBox("ПИД-тест уже выполняется. Дождитесь завершения или остановите его.",
                     "Калибровка ПИД", wxOK | wxICON_INFORMATION, this);
        return;
    }
    const DeviceState st = devices_->getState(deviceId_);
    if (!st.connected) {
        wxMessageBox("Нет связи с печью. Дождитесь связи и повторите запуск.",
                     "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }
    if (st.mode != 0 && st.mode != 3) {
        wxMessageBox("Печь должна быть в режиме «Стоп» или «Завершено».",
                     "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }
    if (st.output != 0) {
        wxMessageBox(wxString::Format(
            "Выходная мощность печи сейчас %.1f %%. Проверьте P.StP=0, P.min=0 и что печь стоит.",
            st.output / 10.0), "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }
    if (!st.error.empty()) {
        wxMessageBox("Прибор сообщает неисправность:\n" +
                     wxString::FromUTF8(st.error.c_str()),
                     "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }
    if (cfg.preheatEnabled && std::isfinite(st.temperature) &&
        st.temperature > cfg.preheatTemp + std::max(1.0, cfg.hys)) {
        wxMessageBox(wxString::Format(
            "Температура печи %.1f °C выше температуры прогрева %.0f °C.\n\n"
            "Остудите печь ниже температуры прогрева или измените её: при разных "
            "начальных условиях калибровка будет искажена.",
            st.temperature, cfg.preheatTemp),
            "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }

    const int slot = (st.program >= 1 && st.program <= 3) ? st.program : 1;
    const int holdMin = std::min(cfg.maxTimeSec / 60, 1092);
    const wxString cycleText = cfg.autoCycles
        ? wxString("автоматически — до устойчивости последних 3 циклов, не дольше max_time")
        : wxString::Format("%d полных циклов вручную (после них расчёт)", cfg.minCycles);
    wxString programInfo;
    if (cfg.preheatEnabled) {
        programInfo = wxString::Format(
            "двухшаговой: шаг 1 — прогрев %.0f °C, выход %d мин, выдержка %d мин; "
            "шаг 2 — уставка %d °C, время выхода 0 мин, выдержка %d мин%s",
            cfg.preheatTemp, cfg.preheatRampMin, cfg.preheatHoldMin,
            static_cast<int>(cfg.setpoint), holdMin,
            (cfg.maxTimeSec / 60 > 1092)
                ? " (ограничено пределом 1092 мин; HeatControl остановит по max_time)" : "");
    } else {
        programInfo = wxString::Format(
            "одношаговой: уставка %d °C, время выхода 0 мин, выдержка %d мин%s",
            static_cast<int>(cfg.setpoint), holdMin,
            (cfg.maxTimeSec / 60 > 1092)
                ? " (ограничено пределом 1092 мин; HeatControl остановит по max_time)" : "");
    }
    wxString text = wxString::Format(
        "Печь %d, программа (ПРГ) %d.\n\n"
        "Тест работает в двухпозиционном режиме rEG.t=CPr: выход только 0 или 100 %%. "
        "ПИД-параметры прибора в тесте не участвуют.\n\n"
        "УБЕДИТЕСЬ, что на панели ТРМ251 заданы:\n"
        "  • rEG.t = CPr (двухпозиционный);\n"
        "  • P.StP = 0 и P.min = 0 (в «Стоп» мощность 0);\n"
        "  • HYS.C = %.1f °C — полная ширина гистерезиса (переключение ±%.2f °C);\n"
        "  • dEL = 0 и HoLd = 0;\n"
        "  • max_temp = %d °C (защитный предел в HeatControl).\n\n"
        "Параметры теста: уставка %d °C; max_temp %d °C; max_time %d мин; "
        "число циклов: %s; HYS.C %.1f °C; tHP %.2f с; t.L %.3f с (tHP/t.L "
        "в CPr не участвуют, сохраняются для будущего PID).\n\n"
        "ВНИМАНИЕ: программа ПРГ %d в приборе будет заменена %s. "
        "Прежнее задание этой программы будет потеряно.\n\n"
        "Тест начнёт нагревать печь до уставки. При потере связи HeatControl "
        "не прерывает тест; прибор должен завершить шаг по своей выдержке. "
        "Тем не менее надёжнее не терять Wi-Fi.\n\n"
        "ВАЖНО: во время теста НЕ закрывайте HeatControl и НЕ запускайте обновление "
        "программы. При закрытии программа предупредит и остановит печь; активный "
        "тест не сохраняется между запусками.\n\n"
        "Результат и рекомендации будут записаны в журнал (группа «ПИД») и "
        "показаны здесь. Параметры в прибор придётся ввести вручную.\n\n"
        "Запустить тест?",
        deviceId_, slot, cfg.hys, cfg.hys / 2.0, static_cast<int>(cfg.maxTemp),
        static_cast<int>(cfg.setpoint), static_cast<int>(cfg.maxTemp),
        cfg.maxTimeSec / 60, cycleText, cfg.hys, cfg.thpSec, cfg.tlSec,
        slot, programInfo);

    if (wxMessageBox(text, "Калибровка ПИД — подтверждение",
                     wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
        return;

    if (!controller_->start(deviceId_, cfg, err)) {
        wxMessageBox("Не удалось запустить тест:\n" + err,
                     "Калибровка ПИД", wxOK | wxICON_ERROR, this);
        return;
    }
    refreshDynamic();
}

void PidSetupPanel::onStop(wxCommandEvent&) {
    if (!controller_ || !controller_->isActiveFor(deviceId_)) return;
    if (wxMessageBox("Прервать ПИД-тест и остановить печь?\n"
                     "Результат не будет выдан, событие прерывания попадёт в журнал.",
                     "Калибровка ПИД", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
        return;
    controller_->stopByUser(deviceId_);
    refreshDynamic();
}

void PidSetupPanel::onLog(wxCommandEvent&) {
    LogDialog dlg(this, deviceId_, true);
    dlg.ShowModal();
}

void PidSetupPanel::onHelp(wxCommandEvent&) {
    HelpManager::showHelp(this, "pid_tuning");
}

void PidSetupPanel::onTimer(wxTimerEvent&) {
    refreshDynamic();
}

void PidSetupPanel::refreshDynamic() {
    if (!controller_) return;
    const PidTestController::Snapshot snap = controller_->snapshot(deviceId_);
    const wxString text = snap.liveText;
    if (live_->GetValue() != text) live_->SetValue(text);

    const bool active = snap.active;
    const bool anyActive = controller_->isActive();
    btnStart_->Enable(!anyActive);
    btnStop_->Enable(active);
    const bool editable = !anyActive;
    spSetpoint_->Enable(editable);
    spHys_->Enable(editable);
    spMaxTemp_->Enable(editable);
    spMaxTime_->Enable(editable);
    autoCyclesCheck_->Enable(editable);
    spMinCycles_->Enable(editable && !autoCyclesCheck_->GetValue());
    spThp_->Enable(editable);
    spTl_->Enable(editable);
    preheatCheck_->Enable(editable);
    const bool pre = preheatCheck_->GetValue();
    spPreheatTemp_->Enable(editable && pre);
    spPreheatRamp_->Enable(editable && pre);
    spPreheatHold_->Enable(editable && pre);

    if (lastActive_ && !active) loadResultFromDb();
    lastActive_ = active;
}

// ============================================================
//  PidTuneDialog
// ============================================================
PidTuneDialog::PidTuneDialog(wxWindow* parent, int initialDeviceId,
                             PidTestController* controller,
                             DeviceManager* devices,
                             Database* db)
    : wxDialog(parent, wxID_ANY, "Калибровка ПИД",
               wxDefaultPosition, wxSize(760, 760),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , controller_(controller)
    , devices_(devices)
    , db_(db)
{
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(new wxStaticText(this, wxID_ANY, "Печь:"),
             0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    deviceChoice_ = new wxChoice(this, wxID_ANY);
    deviceChoice_->SetMinSize(wxSize(260, -1));
    top->Add(deviceChoice_, 0, wxALIGN_CENTER_VERTICAL);
    v->Add(top, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10);

    bodySizer_ = new wxBoxSizer(wxVERTICAL);
    v->Add(bodySizer_, 1, wxEXPAND);

    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);
    bottom->AddStretchSpacer();
    wxButton* btnClose = new wxButton(this, wxID_CANCEL, "Закрыть");
    bottom->Add(btnClose, 0);
    v->Add(bottom, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    if (db_) {
        DeviceRepository repo(*db_);
        std::vector<Device> all;
        if (repo.listAll(all)) {
            int sel = 0;
            for (const auto& d : all) {
                if (!d.enable || !d.service) continue;
                deviceChoice_->Append(wxString::FromUTF8(d.name.c_str()));
                deviceIds_.push_back(d.id);
                if (d.id == initialDeviceId)
                    sel = static_cast<int>(deviceIds_.size()) - 1;
            }
            if (!deviceIds_.empty()) {
                deviceChoice_->SetSelection(sel);
                setDevice(deviceIds_[sel]);
            } else {
                bodySizer_->Add(new wxStaticText(this, wxID_ANY,
                    "Нет включённых и обслуживаемых печей."), 0, wxALL, 12);
            }
        }
    }

    deviceChoice_->Bind(wxEVT_CHOICE, &PidTuneDialog::onDeviceChanged, this);
    Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); }, btnClose->GetId());
    HelpManager::bindF1(this, "pid_tuning");
    SetMinSize(wxSize(620, 620));
    CentreOnParent();
}

void PidTuneDialog::setDevice(int deviceId) {
    if (panel_) {
        bodySizer_->Detach(panel_);
        panel_->Destroy();
        panel_ = nullptr;
    }
    panel_ = new PidSetupPanel(this, deviceId, controller_, devices_, db_);
    bodySizer_->Add(panel_, 1, wxEXPAND);
    Layout();
}

void PidTuneDialog::onDeviceChanged(wxCommandEvent&) {
    const int sel = deviceChoice_->GetSelection();
    if (sel < 0 || sel >= static_cast<int>(deviceIds_.size())) return;
    setDevice(deviceIds_[sel]);
}
