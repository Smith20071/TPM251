#pragma once
#include <wx/wx.h>
#include <wx/spinctrl.h>
#include <wx/timer.h>
#include <vector>
#include "data/Models.h"
#include "services/PidTuner.h"

class Database;
class DeviceManager;
class PidTestController;

// ============================================================
//  Вкладка «Подбор ПИД» для одной печи.
//  Используется и в редактировании печи (DeviceDialog), и в отдельном
//  диалоге «Подбор ПИД…» из меню (доступен оператору).
// ============================================================
class PidSetupPanel : public wxPanel {
public:
    PidSetupPanel(wxWindow* parent, int deviceId,
                  PidTestController* controller,
                  DeviceManager* devices,
                  Database* db);

    // Сохранить значения полей в копию Device (вызывается при ОК формы печи).
    void applyToDevice(Device& d) const;

private:
    void createControls();
    void loadFromDevice();
    void loadResultFromDb();
    void refreshDynamic();
    void onTimer(wxTimerEvent&);
    void onStart(wxCommandEvent&);
    void onStop(wxCommandEvent&);
    void onLog(wxCommandEvent&);
    void onHelp(wxCommandEvent&);
    bool readConfig(pidtune::Config& cfg, wxString& error) const;

    int deviceId_ = 0;
    PidTestController* controller_ = nullptr;
    DeviceManager* devices_ = nullptr;
    Database* db_ = nullptr;
    bool lastActive_ = false;
    bool loading_ = false;
    bool preheatTempAuto_ = true;

    wxSpinCtrl*       spSetpoint_ = nullptr;
    wxSpinCtrlDouble* spHys_ = nullptr;
    wxSpinCtrl*       spMaxTemp_ = nullptr;
    wxSpinCtrl*       spMaxTime_ = nullptr;
    wxSpinCtrl*       spMinCycles_ = nullptr;
    wxCheckBox*       autoCyclesCheck_ = nullptr;
    wxCheckBox*       preheatCheck_ = nullptr;
    wxSpinCtrl*       spPreheatTemp_ = nullptr;
    wxSpinCtrl*       spPreheatRamp_ = nullptr;
    wxSpinCtrl*       spPreheatHold_ = nullptr;
    wxSpinCtrlDouble* spThp_ = nullptr;
    wxSpinCtrlDouble* spTl_ = nullptr;
    wxStaticText*     info_ = nullptr;
    wxTextCtrl*       live_ = nullptr;
    wxTextCtrl*       result_ = nullptr;
    wxButton*         btnStart_ = nullptr;
    wxButton*         btnStop_ = nullptr;
    wxButton*         btnLog_ = nullptr;
    wxTimer           timer_;
};

// ============================================================
//  Отдельный диалог «Подбор ПИД…» с выбором печи.
// ============================================================
class PidTuneDialog : public wxDialog {
public:
    PidTuneDialog(wxWindow* parent, int initialDeviceId,
                  PidTestController* controller,
                  DeviceManager* devices,
                  Database* db);

private:
    void onDeviceChanged(wxCommandEvent&);
    void setDevice(int deviceId);

    PidTestController* controller_ = nullptr;
    DeviceManager* devices_ = nullptr;
    Database* db_ = nullptr;
    wxChoice* deviceChoice_ = nullptr;
    wxBoxSizer* bodySizer_ = nullptr;
    PidSetupPanel* panel_ = nullptr;
    std::vector<int> deviceIds_;
};
