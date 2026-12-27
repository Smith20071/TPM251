#include "ui/WarmupDialog.h"
#include "services/WarmupScheduler.h"
#include "utils/WindowState.h"

#include <wx/statline.h>
#include <algorithm>
#include <ctime>

namespace {

wxString fmtTicks(long long ticks) {
    if (ticks <= 0) return wxString("—");
    return wxDateTime(static_cast<time_t>(ticks)).Format("%d.%m.%Y %H:%M");
}

wxString fmtDuration(long long seconds) {
    if (seconds < 0) seconds = 0;
    const long long h = seconds / 3600;
    const long long m = (seconds % 3600) / 60;
    if (h > 0) return wxString::Format("%lld ч %lld мин", h, m);
    if (m > 0) return wxString::Format("%lld мин", m);
    return wxString("меньше минуты");
}

} // namespace

WarmupDialog::WarmupDialog(wxWindow* parent, const wxString& deviceName,
                           const Device& device, const WarmupTask* currentTask)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("Прогрев печи — %s", deviceName),
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , device_(device)
{
    int temp = currentTask ? currentTask->temp : device.warmup_temp;
    int ramp = currentTask ? currentTask->ramp_min : device.warmup_ramp_min;
    int hold = currentTask ? currentTask->hold_min : device.warmup_hold_min;
    int extra = currentTask ? currentTask->extra_min : device.warmup_extra_min;
    int slot = currentTask ? currentTask->slot : device.warmup_slot;
    if (temp < 1) temp = 400;
    if (ramp < 0) ramp = 60;
    if (hold < 1) hold = 120;
    if (extra < 1) extra = 20;
    if (slot < 1 || slot > 3) slot = 3;

    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
    wxFlexGridSizer* grid = new wxFlexGridSizer(2, 8, 10);
    grid->AddGrowableCol(1, 1);

    auto addRow = [&](const wxString& label, wxWindow* ctrl) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0,
                  wxALIGN_CENTER_VERTICAL);
        grid->Add(ctrl, 1, wxEXPAND);
    };

    temp_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                           wxSize(130, -1), wxSP_ARROW_KEYS, 1, 1260, temp);
    temp_->SetToolTip("Уставка, на которую печь должна выйти к моменту готовности, °C.");
    addRow("Уставка, °C:", temp_);

    ramp_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                           wxSize(130, -1), wxSP_ARROW_KEYS, 0, 1092, ramp);
    ramp_->SetToolTip("Время выхода на уставку (защита футеровки от термоудара), мин.");
    addRow("Время выхода на уставку, мин:", ramp_);

    hold_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                           wxSize(130, -1), wxSP_ARROW_KEYS, 1, 1092, hold);
    hold_->SetToolTip("Основная выдержка при уставке — собственно прогрев печи, мин.");
    addRow("Время выдержки (прогрев), мин:", hold_);

    extra_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                            wxSize(130, -1), wxSP_ARROW_KEYS, 1, 1092, extra);
    extra_->SetToolTip("Дополнительный шаг: печь продолжает греть при той же уставке "
                       "после момента готовности. В это время можно остановить печь "
                       "и запустить свою программу.");
    addRow("Подогрев после готовности, мин:", extra_);

    slot_ = new wxChoice(this, wxID_ANY);
    for (int i = 1; i <= 3; ++i)
        slot_->Append(wxString::Format("ПРГ %d", i));
    slot_->SetSelection(slot - 1);
    slot_->SetToolTip("Слот программы ТРМ251, в который будет записан прогрев "
                      "в момент старта. Содержимое слота будет заменено.");
    addRow("Слот программы:", slot_);

    wxBoxSizer* dtRow = new wxBoxSizer(wxHORIZONTAL);
    wxDateTime ready;
    if (currentTask && currentTask->ready_at > 0) {
        ready = wxDateTime(static_cast<time_t>(currentTask->ready_at));
    } else {
        int readyMin = device.warmup_ready_min;
        if (readyMin < 0 || readyMin > 1439) readyMin = 510;
        ready = WarmupScheduler::nextOccurrence(readyMin, ramp + hold,
                                                wxDateTime::Now());
    }
    // Дата — с кнопкой-календарём (как в журнале/телеметрии), без
    // стрелок «прибавить/убавить».
    date_ = new wxDatePickerCtrl(this, wxID_ANY, ready,
                                 wxDefaultPosition, wxDefaultSize,
                                 wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    time_ = new wxTimePickerCtrl(this, wxID_ANY, ready);
    dtRow->Add(date_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    dtRow->Add(time_, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(new wxStaticText(this, wxID_ANY, "Готовность к:"), 0,
              wxALIGN_CENTER_VERTICAL);
    grid->Add(dtRow, 1, wxEXPAND);

    v->Add(grid, 0, wxEXPAND | wxALL, 12);

    preview_ = new wxStaticText(this, wxID_ANY, "");
    wxFont pf = preview_->GetFont();
    pf.SetWeight(wxFONTWEIGHT_BOLD);
    preview_->SetFont(pf);
    v->Add(preview_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    wxStaticText* hint = new wxStaticText(this, wxID_ANY,
        "«Старт» — сохранить параметры и взвести планировщик на рассчитанное время "
        "старта. «Сохранить» — сохранить параметры печи, не взводя и не изменяя "
        "задание планировщика. После взвода можно продолжать работать с печью как "
        "обычно: в момент старта HeatControl запишет два шага прогрева в выбранный "
        "ПРГ и запустит программу. Не выключайте компьютер и HeatControl до старта "
        "прогрева.");
    hint->Wrap(520);
    wxFont hf = hint->GetFont();
    hf.SetPointSize(std::max(7, hf.GetPointSize() - 1));
    hint->SetFont(hf);
    hint->SetForegroundColour(wxColour(110, 110, 110));
    v->Add(hint, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    v->AddStretchSpacer(1);

    wxBoxSizer* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    wxButton* startBtn = new wxButton(this, wxID_ANY, "Старт");
    startBtn->SetToolTip(
        "Сохранить параметры и взвести планировщик прогрева на рассчитанное "
        "время старта.");
    wxButton* saveBtn = new wxButton(this, wxID_ANY, "Сохранить");
    saveBtn->SetToolTip(
        "Сохранить параметры печи, не взводя и не изменяя задание "
        "планировщика.");
    wxButton* cancelBtn = new wxButton(this, wxID_CANCEL, "Отменить");
    cancelBtn->SetToolTip("Закрыть карточку без сохранения изменений.");
    buttons->Add(startBtn, 0, wxRIGHT, 6);
    buttons->Add(saveBtn, 0, wxRIGHT, 6);
    buttons->Add(cancelBtn, 0);
    v->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    SetSizerAndFit(v);
    startBtn->SetDefault();
    SetEscapeId(wxID_CANCEL);

    // Минимальный размер — по фактическому sizer'у (учитывает шрифт/DPI);
    // сохранённые положение и размер применяет WindowState.
    const wxSize fitted = GetSize();
    const wxSize defSize(std::max(560, fitted.x), std::max(500, fitted.y));
    const wxSize minSize(fitted.x, fitted.y);
    WindowState::attach(this, "dlg.warmup", defSize, minSize);

    startBtn->Bind(wxEVT_BUTTON, &WarmupDialog::onStart, this);
    saveBtn->Bind(wxEVT_BUTTON, &WarmupDialog::onSave, this);
    cancelBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        EndModal(wxID_CANCEL);
    });

    auto onSpin = [this](wxCommandEvent&) { updatePreview(); };
    for (wxSpinCtrl* sp : { temp_, ramp_, hold_, extra_ }) {
        sp->Bind(wxEVT_SPINCTRL, onSpin);
        sp->Bind(wxEVT_TEXT, onSpin);
    }
    date_->Bind(wxEVT_DATE_CHANGED, [this](wxDateEvent&) { updatePreview(); });
    time_->Bind(wxEVT_TIME_CHANGED, [this](wxDateEvent&) { updatePreview(); });

    updatePreview();
}

bool WarmupDialog::computeTimes(long long& readyAt, long long& startAt,
                                int* readyMinOfDay) const {
    wxDateTime ready = date_->GetValue();
    const wxDateTime tv = time_->GetValue();
    if (!ready.IsValid()) return false;
    ready.SetHour(tv.GetHour());
    ready.SetMinute(tv.GetMinute());
    ready.SetSecond(0);
    ready.SetMillisecond(0);
    readyAt = static_cast<long long>(ready.GetTicks());
    startAt = readyAt -
        static_cast<long long>(ramp_->GetValue() + hold_->GetValue()) * 60;
    if (readyMinOfDay)
        *readyMinOfDay = ready.GetHour() * 60 + ready.GetMinute();
    return true;
}

void WarmupDialog::updatePreview() {
    long long readyAt = 0, startAt = 0;
    if (!computeTimes(readyAt, startAt)) {
        preview_->SetForegroundColour(*wxRED);
        preview_->SetLabel("Укажите корректную дату и время готовности.");
        return;
    }
    const long long now = static_cast<long long>(std::time(nullptr));
    const long long endExtra = readyAt +
        static_cast<long long>(extra_->GetValue()) * 60;
    if (startAt <= now) {
        preview_->SetForegroundColour(*wxRED);
        preview_->SetLabel(wxString::Format(
            "Старт %s уже в прошлом. Выберите более позднее время готовности "
            "или уменьшите время выхода/выдержки.", fmtTicks(startAt)));
    } else {
        preview_->SetForegroundColour(wxColour(20, 90, 30));
        preview_->SetLabel(wxString::Format(
            "Старт программы: %s (через %s)\nГотовность: %s\nДоп. подогрев до: %s",
            fmtTicks(startAt), fmtDuration(startAt - now),
            fmtTicks(readyAt), fmtTicks(endExtra)));
    }
    Layout();
}

bool WarmupDialog::validateAndCollect() {
    const int temp = temp_->GetValue();
    const int ramp = ramp_->GetValue();
    const int hold = hold_->GetValue();
    const int extra = extra_->GetValue();
    const int slotSel = slot_->GetSelection();
    if (temp < 1 || temp > 1260 || ramp < 0 || ramp > 1092 ||
        hold < 1 || hold > 1092 || extra < 1 || extra > 1092) {
        wxMessageBox("Проверьте параметры прогрева: значения вне допустимых "
                     "пределов.", "Прогрев печи", wxOK | wxICON_WARNING, this);
        return false;
    }
    if (slotSel < 0 || slotSel > 2) {
        wxMessageBox("Выберите слот программы.", "Прогрев печи",
                     wxOK | wxICON_WARNING, this);
        return false;
    }
    long long readyAt = 0, startAt = 0;
    int readyMinOfDay = 0;
    if (!computeTimes(readyAt, startAt, &readyMinOfDay)) {
        wxMessageBox("Укажите корректную дату и время готовности.",
                     "Прогрев печи", wxOK | wxICON_WARNING, this);
        return false;
    }
    const long long now = static_cast<long long>(std::time(nullptr));
    if (startAt <= now) {
        wxMessageBox(wxString::Format(
            "Расчётный старт прогрева (%s) уже в прошлом.\n\n"
            "Выберите более позднее время готовности или уменьшите время "
            "выхода/выдержки.", fmtTicks(startAt)),
            "Прогрев печи", wxOK | wxICON_WARNING, this);
        return false;
    }
    result_.temp = temp;
    result_.rampMin = ramp;
    result_.holdMin = hold;
    result_.extraMin = extra;
    result_.slot = slotSel + 1;
    result_.readyMinOfDay = readyMinOfDay;
    result_.readyAt = readyAt;
    result_.startAt = startAt;
    return true;
}

void WarmupDialog::onStart(wxCommandEvent&) {
    if (!validateAndCollect()) return;
    result_.action = WarmupDialogAction::Start;
    EndModal(wxID_OK);
}

void WarmupDialog::onSave(wxCommandEvent&) {
    if (!validateAndCollect()) return;
    result_.action = WarmupDialogAction::Save;
    EndModal(wxID_OK);
}
