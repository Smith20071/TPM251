#include "ui/SettingsDialog.h"
#include "services/EventLog.h"

SettingsDialog::SettingsDialog(wxWindow* parent, SettingsRepository& repo)
    : wxDialog(parent, wxID_ANY, "Общие настройки",
               wxDefaultPosition, wxSize(480, 320),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
{
    if (!repo_.load(settings_)) {
        wxMessageBox("Не удалось загрузить настройки:\n"
                     + wxString::FromUTF8(repo_.lastError())
                     + "\n\nБудут использованы значения по умолчанию.",
                     "Настройки", wxOK | wxICON_WARNING, this);
    }
    oldSettings_ = settings_;
    createControls();
    fillControls();
    CentreOnParent();
}

void SettingsDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxFlexGridSizer* grid = new wxFlexGridSizer(3, 2, 8, 8);
    grid->AddGrowableCol(1, 1);

    grid->Add(new wxStaticText(this, wxID_ANY, "Период опроса, с:"),
              0, wxALIGN_CENTER_VERTICAL);
    pollCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                               wxDefaultPosition, wxDefaultSize,
                               wxSP_ARROW_KEYS, 1, 3600, 5);
    grid->Add(pollCtrl_, 0);

    grid->Add(new wxStaticText(this, wxID_ANY, "Раскладка плиток:"),
              0, wxALIGN_CENTER_VERTICAL);
    layoutChoice_ = new wxChoice(this, wxID_ANY);
    layoutChoice_->Append("1 печь");
    layoutChoice_->Append("2 печи");
    layoutChoice_->Append("4 печи");
    layoutChoice_->Append("8 печей");
    grid->Add(layoutChoice_, 0);

    v->Add(grid, 0, wxEXPAND | wxALL, 12);

    confirmCheck_ = new wxCheckBox(this, wxID_ANY,
        "Подтверждать запуск программы на печи");
    v->Add(confirmCheck_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    wxStaticText* hint = new wxStaticText(this, wxID_ANY,
        "Период опроса общий для всех печей. Параметры подключения "
        "каждой печи настраиваются в разделе «Настройки - Устройства».");
    wxFont f = hint->GetFont();
    f.SetStyle(wxFONTSTYLE_ITALIC);
    hint->SetFont(f);
    hint->SetForegroundColour(wxColour(120, 120, 120));
    v->Add(hint, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    h->AddStretchSpacer();
    h->Add(new wxButton(this, wxID_OK, "Сохранить"), 0, wxRIGHT, 6);
    h->Add(new wxButton(this, wxID_CANCEL, "Отмена"), 0);
    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    SetSizer(v);

    Bind(wxEVT_BUTTON, &SettingsDialog::onSave,  this, wxID_OK);
    Bind(wxEVT_BUTTON, &SettingsDialog::onClose, this, wxID_CANCEL);
}

void SettingsDialog::fillControls() {
    pollCtrl_->SetValue(settings_.poll_interval_sec);
    confirmCheck_->SetValue(settings_.confirm_start);

    int layoutIdx = 0;  // по умолчанию 1 печь
    switch (settings_.last_layout) {
    case 1: layoutIdx = 0; break;
    case 2: layoutIdx = 1; break;
    case 4: layoutIdx = 2; break;
    case 8: layoutIdx = 3; break;
    default: layoutIdx = 2; break;  // 4 по умолчанию
    }
    layoutChoice_->SetSelection(layoutIdx);
}

bool SettingsDialog::collectSettings() {
    settings_.poll_interval_sec = pollCtrl_->GetValue();
    settings_.confirm_start     = confirmCheck_->GetValue();

    static const int layouts[] = { 1, 2, 4, 8 };
    int sel = layoutChoice_->GetSelection();
    if (sel == wxNOT_FOUND) sel = 2;  // 4 печи
    settings_.last_layout = layouts[sel];

    // Остальные поля (last_user_name, last_device_id, window_x/y/w/h)
    // не редактируются здесь и сохраняются такими, какими были загружены.

    return true;
}

void SettingsDialog::onSave(wxCommandEvent&) {
    if (!collectSettings()) return;
    if (!repo_.save(settings_)) {
        wxMessageBox("Не удалось сохранить настройки:\n"
                     + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    wxString ch;
    EventLog::diff("Период опроса",       oldSettings_.poll_interval_sec, settings_.poll_interval_sec, ch);
    EventLog::diff("Подтверждать запуск", oldSettings_.confirm_start,     settings_.confirm_start,     ch);
    EventLog::diff("Раскладка",           oldSettings_.last_layout,       settings_.last_layout,       ch);
    if (!ch.IsEmpty())
        EventLog::write("Изменены общие настройки", ch);

    EndModal(wxID_OK);
}

void SettingsDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}