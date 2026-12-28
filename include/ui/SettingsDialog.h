#pragma once
#include <wx/wx.h>
#include <wx/spinctrl.h>
#include <wx/choice.h>
#include "data/Models.h"
#include "data/SettingsRepository.h"

class SettingsDialog : public wxDialog {
public:
    SettingsDialog(wxWindow* parent, SettingsRepository& repo);
    bool PollingChanged() const {
        return settings_.poll_interval_sec != oldSettings_.poll_interval_sec ||
               settings_.read_attempts != oldSettings_.read_attempts;
    }

private:
    void createControls();
    void fillControls();
    bool collectSettings();

    void onSave(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onBrowseUpdateFolder(wxCommandEvent&);
    void onClearUpdateFolder(wxCommandEvent&);

    SettingsRepository& repo_;
    AppSettings         settings_;
    AppSettings         oldSettings_;   // снимок «было» для логирования

    // Опрос и телеметрия
    wxSpinCtrl* pollCtrl_;
    wxSpinCtrl* readAttemptsCtrl_;

    // Поведение
    wxCheckBox* confirmCheck_;
    
    wxChoice* closeActionChoice_;

    wxSpinCtrl* historyDepthCtrl_;
    wxCheckBox* soundEnabledCheck_;
    wxSpinCtrl* soundDurationCtrl_;
    wxSpinCtrl* soundVolumeCtrl_;

    // Обновления программы
    wxTextCtrl* updateLocalDirCtrl_;
    wxButton*   updateLocalBrowseBtn_;
    wxButton*   updateLocalClearBtn_;
    wxChoice*   updateModeChoice_;

    // Статистика программы
    wxCheckBox* statsCheck_;
};
