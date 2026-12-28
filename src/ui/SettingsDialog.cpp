#include "ui/SettingsDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include "services/EventLog.h"
#include <algorithm>
#include <wx/dirdlg.h>
#include <wx/filename.h>

SettingsDialog::SettingsDialog(wxWindow* parent, SettingsRepository& repo)
    : wxDialog(parent, wxID_ANY, "Общие настройки",
               wxDefaultPosition, wxSize(640, 720),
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
    // Минимальный размер берём из sizer с учётом текущего шрифта/DPI:
    // сохранённый старый размер окна не должен обрезать кнопки.
    const wxSize fitted = GetSize();
    const wxSize defSize(std::max(640, fitted.x), std::max(720, fitted.y));
    const wxSize minSize(std::max(620, fitted.x), fitted.y);
    SetSize(defSize);
    WindowState::attach(this, "dlg.settings", defSize, minSize);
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

    grid->Add(new wxStaticText(this, wxID_ANY, "Количество попыток чтения:"),
              0, wxALIGN_CENTER_VERTICAL);
    readAttemptsCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                       wxDefaultPosition, wxDefaultSize,
                                       wxSP_ARROW_KEYS, 1, 5, 3);
    readAttemptsCtrl_->SetToolTip(
        "Сколько раз подряд программа пытается прочитать блок данных, прежде чем "
        "зафиксировать потерю связи.\n"
        "1 — фиксировать с первого сбоя; 3 — первая попытка и два повтора.\n"
        "Кратковременные сбои, устранённые повтором, остаются только в файловом журнале.");
    grid->Add(readAttemptsCtrl_, 0);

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
                       "Локальная папка обновлений (необязательно):"),
                   0, wxLEFT | wxRIGHT | wxTOP, 6);
    wxBoxSizer* updateLocalRow = new wxBoxSizer(wxHORIZONTAL);
    updateLocalDirCtrl_ = new wxTextCtrl(this, wxID_ANY);
    updateLocalDirCtrl_->SetHint("Например: F:\\HeatControl-updates");
    updateLocalDirCtrl_->SetToolTip(
        "Папка с update.json и пакетом обновления. Если в ней есть обновление "
        "новее установленного, оно используется первым.\n"
        "Если папка пуста или не содержит обновления, проверяются hc.cnclink.ru "
        "и Яндекс.Диск.");
    updateLocalRow->Add(updateLocalDirCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    updateLocalBrowseBtn_ = new wxButton(this, wxID_ANY, "Обзор…");
    updateLocalRow->Add(updateLocalBrowseBtn_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    updateLocalClearBtn_ = new wxButton(this, wxID_ANY, "Очистить");
    updateLocalRow->Add(updateLocalClearBtn_, 0, wxALIGN_CENTER_VERTICAL);
    updateBox->Add(updateLocalRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 6);

    wxStaticText* updateSourcesHint = new wxStaticText(this, wxID_ANY,
        "Порядок проверки: локальная папка -> hc.cnclink.ru -> Яндекс.Диск. "
        "Локальная папка необязательна; пустое поле её отключает.");
    updateSourcesHint->SetForegroundColour(wxColour(120, 120, 120));
    updateSourcesHint->Wrap(480);
    updateBox->Add(updateSourcesHint, 0, wxLEFT | wxRIGHT | wxTOP, 6);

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

    // --- Статистика: обезличенные параметры, согласие включено по умолчанию ---
    const wxString statsInfoText =
        "Данная статистика обезличена и включает только следующие параметры: "
        "случайный ID установки (12 цифр), версия программы и номер сборки. "
        "При включённой галочке обезличенный отчёт отправляется при каждом "
        "запуске программы на https://hc.cnclink.ru/api/stats; при снятой — "
        "не отправляется. "
        "Статистика поможет нам в развитии программы.";
    wxBoxSizer* statsBox = new wxBoxSizer(wxVERTICAL);
    statsCheck_ = new wxCheckBox(this, wxID_ANY, "Отправлять статистику");
    statsCheck_->SetToolTip(statsInfoText);
    statsBox->Add(statsCheck_, 0, wxBOTTOM, 4);
    wxStaticText* statsInfo = new wxStaticText(this, wxID_ANY, statsInfoText);
    statsInfo->Wrap(520);
    statsBox->Add(statsInfo, 0, wxLEFT, 22);
    v->Add(statsBox, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    wxStaticText* hint = new wxStaticText(this, wxID_ANY,
        "Период опроса и число попыток чтения общие для всех печей. Параметры подключения "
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

    SetSizerAndFit(v);

    Bind(wxEVT_BUTTON, &SettingsDialog::onSave,  this, wxID_OK);
    Bind(wxEVT_BUTTON, &SettingsDialog::onClose, this, wxID_CANCEL);
    Bind(wxEVT_BUTTON, &SettingsDialog::onBrowseUpdateFolder, this,
         updateLocalBrowseBtn_->GetId());
    Bind(wxEVT_BUTTON, &SettingsDialog::onClearUpdateFolder, this,
         updateLocalClearBtn_->GetId());
}

void SettingsDialog::fillControls() {
    pollCtrl_->SetValue(settings_.poll_interval_sec);
    readAttemptsCtrl_->SetValue(settings_.read_attempts);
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

    updateLocalDirCtrl_->SetValue(wxString::FromUTF8(settings_.update_local_dir));
    int mode = 0;   // при старте
    if (settings_.update_mode == "weekly") mode = 1;
    else if (settings_.update_mode == "never") mode = 2;
    updateModeChoice_->SetSelection(mode);

    statsCheck_->SetValue(settings_.send_stats);
}

bool SettingsDialog::collectSettings() {
    settings_.poll_interval_sec = pollCtrl_->GetValue();
    settings_.read_attempts     = readAttemptsCtrl_->GetValue();
    settings_.confirm_start     = confirmCheck_->GetValue();
    settings_.close_action = (closeActionChoice_->GetSelection() == 1)
                             ? "close" : "tray";
    settings_.history_depth_days = historyDepthCtrl_->GetValue();
    settings_.sound_enabled      = soundEnabledCheck_->GetValue();
    settings_.sound_duration_sec = soundDurationCtrl_->GetValue();
    settings_.sound_volume       = soundVolumeCtrl_->GetValue();

    wxString localDir = updateLocalDirCtrl_->GetValue();
    localDir.Trim(true);
    localDir.Trim(false);
    const std::string localDirUtf8 = localDir.utf8_string();
    if (localDirUtf8.size() > 2048 ||
        (!localDir.IsEmpty() && !wxFileName::DirExists(localDir))) {
        wxMessageBox(
            "Укажите существующую папку с обновлениями или оставьте поле пустым.\n"
            "Например: F:\\HeatControl-updates",
            "Обновления программы", wxOK | wxICON_WARNING, this);
        updateLocalDirCtrl_->SetFocus();
        return false;
    }
    settings_.update_local_dir = localDirUtf8;
    switch (updateModeChoice_->GetSelection()) {
        case 1: settings_.update_mode = "weekly"; break;
        case 2: settings_.update_mode = "never";  break;
        default: settings_.update_mode = "start"; break;
    }
    settings_.send_stats = statsCheck_->GetValue();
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
    EventLog::diff("Количество попыток чтения", oldSettings_.read_attempts, settings_.read_attempts, ch);
    EventLog::diff("Подтверждать запуск", oldSettings_.confirm_start,     settings_.confirm_start,     ch);
    EventLog::diff("Раскладка",           oldSettings_.last_layout,       settings_.last_layout,       ch);
    EventLog::diff("Локальная папка обновлений", oldSettings_.update_local_dir,
                   settings_.update_local_dir, ch);
    EventLog::diff("Режим обновлений",    oldSettings_.update_mode,       settings_.update_mode,       ch);
    EventLog::diff("Отправлять статистику", oldSettings_.send_stats,       settings_.send_stats,        ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::SettingsUpdated, ch);

    EndModal(wxID_OK);
}

void SettingsDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void SettingsDialog::onBrowseUpdateFolder(wxCommandEvent&) {
    wxString initial = updateLocalDirCtrl_->GetValue();
    initial.Trim(true);
    initial.Trim(false);
    if (!initial.IsEmpty() && !wxFileName::DirExists(initial))
        initial.clear();
    wxDirDialog dlg(this, "Выберите папку с обновлениями", initial,
                    wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() == wxID_OK)
        updateLocalDirCtrl_->SetValue(dlg.GetPath());
}

void SettingsDialog::onClearUpdateFolder(wxCommandEvent&) {
    updateLocalDirCtrl_->Clear();
}
