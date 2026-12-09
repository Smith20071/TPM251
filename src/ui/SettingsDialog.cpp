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

    v->Add(grid, 0, wxEXPAND | wxALL, 12);

    confirmCheck_ = new wxCheckBox(this, wxID_ANY,
        "Подтверждать запуск программы на печи");
    v->Add(confirmCheck_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    // Действие при закрытии
    wxBoxSizer* closeRow = new wxBoxSizer(wxHORIZONTAL);
    closeRow->Add(new wxStaticText(this, wxID_ANY, "При закрытии окна:"),
                  0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);

    closeActionChoice_ = new wxChoice(this, wxID_ANY);
    closeActionChoice_->Append("Сворачивать в трей (программа продолжает работать)");
    closeActionChoice_->Append("Закрывать программу");
    closeActionChoice_->SetToolTip(
        "Что делать, когда пользователь закрывает главное окно.\n"
        "Сворачивание в трей безопаснее: печь продолжает опрашиваться, телеметрия пишется.");
    closeRow->Add(closeActionChoice_, 1, wxALIGN_CENTER_VERTICAL);

    v->Add(closeRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    // Глубина истории
    wxBoxSizer* depthRow = new wxBoxSizer(wxHORIZONTAL);
    depthRow->Add(new wxStaticText(this, wxID_ANY, "Глубина истории, дней:"),
                  0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);

    historyDepthCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                       wxDefaultPosition, wxDefaultSize,
                                       wxSP_ARROW_KEYS, 1, 3650, 30);
    historyDepthCtrl_->SetToolTip(
        "Сколько дней истории показывать по умолчанию в списке запусков рецептов.\n"
        "По умолчанию 30 дней. Можно менять от 1 до 3650.");
    depthRow->Add(historyDepthCtrl_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(depthRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);    

    // Звуковой сигнал по окончании программы
    soundOnFinishCheck_ = new wxCheckBox(this, wxID_ANY,
        "Звуковой сигнал по окончании программы");
    soundOnFinishCheck_->SetToolTip(
        "Если включено, программа издаст звук, когда печь завершит выполнение программы.");
    v->Add(soundOnFinishCheck_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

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
    if (settings_.close_action == "close") {
        closeActionChoice_->SetSelection(1);
    } else {
        closeActionChoice_->SetSelection(0);   // "tray" по умолчанию
    }

    historyDepthCtrl_->SetValue(settings_.history_depth_days > 0
                                ? settings_.history_depth_days : 30);
    soundOnFinishCheck_->SetValue(settings_.sound_on_finish);
}

bool SettingsDialog::collectSettings() {
    settings_.poll_interval_sec = pollCtrl_->GetValue();
    settings_.confirm_start     = confirmCheck_->GetValue();
    settings_.close_action = (closeActionChoice_->GetSelection() == 1)
                             ? "close" : "tray";
    settings_.history_depth_days = historyDepthCtrl_->GetValue();
    settings_.sound_on_finish = soundOnFinishCheck_->GetValue();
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
        EventLog::write(EventType::SettingsUpdated, ch);

    EndModal(wxID_OK);
}

void SettingsDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}