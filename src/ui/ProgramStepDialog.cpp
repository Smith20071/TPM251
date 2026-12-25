#include "ui/ProgramStepDialog.h"

ProgramStepDialog::ProgramStepDialog(wxWindow* parent, int slot, int stepNumber,
                                     const Step& initial, bool adding)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("%s шаг %d — ПРГ %d",
                                adding ? "Добавить" : "Изменить", stepNumber, slot),
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE)
    , slot_(slot), stepNumber_(stepNumber)
{
    auto* v = new wxBoxSizer(wxVERTICAL);
    auto* grid = new wxFlexGridSizer(3, 2, 8, 10);
    grid->AddGrowableCol(1, 1);
    auto add = [&](const wxString& label, wxWindow* ctrl) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
        grid->Add(ctrl, 1, wxEXPAND);
    };
    temp_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                           wxSize(120, -1), wxSP_ARROW_KEYS, 1, 1260,
                           initial.temp > 0 ? initial.temp : 100);
    rate_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                           wxSize(120, -1), wxSP_ARROW_KEYS, 0, 1092, initial.rate_min);
    hold_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                           wxSize(120, -1), wxSP_ARROW_KEYS, 0, 1092, initial.hold_min);
    add("Уставка, °C:", temp_);
    add("Время выхода на уставку, мин:", rate_);
    add("Время выдержки, мин:", hold_);
    v->Add(grid, 0, wxEXPAND | wxALL, 12);
    auto* hint = new wxStaticText(this, wxID_ANY,
        "Запись выполняется в прибор в режиме «Стоп». После сохранения слот будет прочитан обратно.");
    hint->Wrap(340);
    hint->SetForegroundColour(wxColour(110, 110, 110));
    v->Add(hint, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    wxButton* okBtn = new wxButton(this, wxID_OK, "Сохранить");
    wxButton* cancelBtn = new wxButton(this, wxID_CANCEL, "Отмена");
    buttons->Add(okBtn, 0, wxRIGHT, 6);
    buttons->Add(cancelBtn, 0);
    v->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    SetSizerAndFit(v);
    okBtn->SetDefault();
    SetEscapeId(wxID_CANCEL);
    CentreOnParent();
    temp_->SetFocus();
}

Step ProgramStepDialog::result() const {
    Step s;
    s.number = stepNumber_;
    s.temp = temp_->GetValue();
    s.rate_min = rate_->GetValue();
    s.hold_min = hold_->GetValue();
    return s;
}
