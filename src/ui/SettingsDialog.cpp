#include "ui/SettingsDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include "services/EventLog.h"
#include <algorithm>
#include <wx/filename.h>

SettingsDialog::SettingsDialog(wxWindow* parent, SettingsRepository& repo)
    : wxDialog(parent, wxID_ANY, "Общие настройки",
               wxDefaultPosition, wxSize(640, 680),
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
    WindowState::attach(this, "dlg.settings",
                        wxSize(640, 680), wxSize(620, 620));
    HelpManager::bindF1(this, "settings");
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

    // --- Секция «Звуковое оповещение» ---
    wxStaticBoxSizer* soundBox = new wxStaticBoxSizer(wxVERTICAL, this,
        "Звуковое оповещение");

    soundEnabledCheck_ = new wxCheckBox(this, wxID_ANY,
        "Включить уведомление");
    soundEnabledCheck_->SetToolTip(
        "Если включено, программа будет проигрывать звуковые файлы при завершении программы, "
        "окончании подбора ПИД (finish.wav — рекомендация готова, error.wav — без рекомендации) "
        "или критической ошибке печи.\n"
        "Файлы: data/sounds/finish.wav и data/sounds/error.wav.");
    soundBox->Add(soundEnabledCheck_, 0, wxALL, 6);

    wxFlexGridSizer* soundGrid = new wxFlexGridSizer(2, 2, 6, 8);
    soundGrid->AddGrowableCol(1, 1);

    soundGrid->Add(new wxStaticText(this, wxID_ANY, "Длительность, сек:"),
                   0, wxALIGN_CENTER_VERTICAL);
    soundDurationCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                        wxDefaultPosition, wxDefaultSize,
                                        wxSP_ARROW_KEYS, 10, 3600, 300);
    soundDurationCtrl_->SetToolTip(
        "Сколько секунд играть сигнал в цикле, если оператор не отключил его вручную.\n"
        "По умолчанию 300 секунд (5 минут).");
    soundGrid->Add(soundDurationCtrl_, 0);

    soundGrid->Add(new wxStaticText(this, wxID_ANY, "Громкость, %:"),
                   0, wxALIGN_CENTER_VERTICAL);
    soundVolumeCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                      wxDefaultPosition, wxDefaultSize,
                                      wxSP_ARROW_KEYS, 0, 100, 70);
    soundVolumeCtrl_->SetToolTip(
        "Громкость звукового сигнала: 0 (тихо) — 100 (максимум).");
    soundGrid->Add(soundVolumeCtrl_, 0);

    soundBox->Add(soundGrid, 0, wxEXPAND | wxALL, 6);

    v->Add(soundBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    // --- Секция «Обновления программы» ---
    wxStaticBoxSizer* updateBox = new wxStaticBoxSizer(wxVERTICAL, this,
        "Обновления программы");

    updateBox->Add(new wxStaticText(this, wxID_ANY,
                       "Адрес обновлений (Яндекс.Диск или локальная папка):"),
                   0, wxLEFT | wxRIGHT | wxTOP, 6);
    updateUrlCtrl_ = new wxTextCtrl(this, wxID_ANY);
    updateUrlCtrl_->SetHint("https://disk.yandex.ru/d/... или F:\\HeatControl-test");
    updateUrlCtrl_->SetToolTip(
        "Ссылка на публичную папку Яндекс.Диска или путь к локальной папке тестовых сборок "
        "(update.json, HeatControl.exe, help.zip, resources.zip).\n"
        "Пустое поле — автоматическая проверка отключена.");
    updateBox->Add(updateUrlCtrl_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 6);

    wxBoxSizer* updateModeRow = new wxBoxSizer(wxHORIZONTAL);
    updateModeRow->Add(new wxStaticText(this, wxID_ANY, "Проверять обновления:"),
                       0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    updateModeChoice_ = new wxChoice(this, wxID_ANY);
    updateModeChoice_->Append("При старте программы");
    updateModeChoice_->Append("Раз в неделю");
    updateModeChoice_->Append("Никогда");
    updateModeChoice_->SetToolTip(
        "«При старте программы» — проверять при каждом запуске.\n"
        "«Раз в неделю» — не чаще одного раза в 7 суток.\n"
        "«Никогда» — только вручную из меню «Справка».");
    updateModeRow->Add(updateModeChoice_, 1, wxALIGN_CENTER_VERTICAL);
    updateBox->Add(updateModeRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 6);

    wxStaticText* updateHint = new wxStaticText(this, wxID_ANY,
        "Ручная проверка всегда доступна: «Справка» - «Проверить обновления…».");
    wxFont uf = updateHint->GetFont();
    uf.SetPointSize(std::max(7, uf.GetPointSize() - 1));
    updateHint->SetFont(uf);
    updateHint->SetForegroundColour(wxColour(120, 120, 120));
    updateHint->Wrap(480);
    updateBox->Add(updateHint, 0, wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, 6);

    v->Add(updateBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    wxStaticText* hint = new wxStaticText(this, wxID_ANY,
        "Период опроса общий для всех печей. Параметры подключения "
        "каждой печи настраиваются в разделе «Настройки - Устройства».");
    wxFont f = hint->GetFont();
    f.SetStyle(wxFONTSTYLE_ITALIC);
    hint->SetFont(f);
    hint->SetForegroundColour(wxColour(120, 120, 120));
    hint->Wrap(480);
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
    soundEnabledCheck_->SetValue(settings_.sound_enabled);
    soundDurationCtrl_->SetValue(settings_.sound_duration_sec > 0
                                 ? settings_.sound_duration_sec : 300);
    soundVolumeCtrl_->SetValue(settings_.sound_volume);

    updateUrlCtrl_->SetValue(wxString::FromUTF8(settings_.update_url));
    int mode = 0;   // при старте
    if (settings_.update_mode == "weekly") mode = 1;
    else if (settings_.update_mode == "never") mode = 2;
    updateModeChoice_->SetSelection(mode);
}

bool SettingsDialog::collectSettings() {
    settings_.poll_interval_sec = pollCtrl_->GetValue();
    settings_.confirm_start     = confirmCheck_->GetValue();
    settings_.close_action = (closeActionChoice_->GetSelection() == 1)
                             ? "close" : "tray";
    settings_.history_depth_days = historyDepthCtrl_->GetValue();
    settings_.sound_enabled      = soundEnabledCheck_->GetValue();
    settings_.sound_duration_sec = soundDurationCtrl_->GetValue();
    settings_.sound_volume       = soundVolumeCtrl_->GetValue();

    wxString url = updateUrlCtrl_->GetValue();
    url.Trim(true);
    url.Trim(false);
    const std::string urlUtf8 = url.utf8_string();
    const bool localFolder = !url.IsEmpty() && wxFileName::DirExists(url);
    if (urlUtf8.size() > 2048 ||
        (!urlUtf8.empty() && !localFolder &&
         urlUtf8.compare(0, 8, "https://") != 0 &&
         urlUtf8.compare(0, 7, "http://") != 0)) {
        wxMessageBox(
            "Укажите адрес https:// или http:// либо существующий путь к локальной папке.\n"
            "Например: https://disk.yandex.ru/d/xxxxxxxx или F:\\HeatControl-test",
            "Обновления программы", wxOK | wxICON_WARNING, this);
        updateUrlCtrl_->SetFocus();
        return false;
    }
    settings_.update_url = urlUtf8;
    switch (updateModeChoice_->GetSelection()) {
        case 1: settings_.update_mode = "weekly"; break;
        case 2: settings_.update_mode = "never";  break;
        default: settings_.update_mode = "start"; break;
    }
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
    EventLog::diff("Адрес обновлений",    oldSettings_.update_url,        settings_.update_url,        ch);
    EventLog::diff("Режим обновлений",    oldSettings_.update_mode,       settings_.update_mode,       ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::SettingsUpdated, ch);

    EndModal(wxID_OK);
}

void SettingsDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}
