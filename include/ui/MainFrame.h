#pragma once
#include <wx/wx.h>
#include <wx/taskbar.h>
#include <wx/sound.h>
#include "data/Models.h"
#include "modbus/DeviceState.h"

class DeviceManager;
class DashboardPanel;

class MainFrame : public wxFrame {
public:
    MainFrame(const User& user, DeviceManager& devices);
    ~MainFrame() override;

    const User& currentUser() const { return user_; }

private:
    enum {
        ID_Materials = wxID_HIGHEST + 1,
        ID_Modes,
        ID_Cooling,
        ID_Defaults,
        ID_Parts,
        ID_Routes,      // новый
        ID_Log,
        ID_Users,
        ID_Settings,
        ID_Devices,
        ID_ImportDefaults,
        ID_HelpContents,        // <-- должен быть здесь
        ID_TrayOpen,      // новый
        ID_TrayExit,      // новый
        ID_StopAlarm,     // новый       
    };

    void createMenuBar();
    void createStatusBar();
    void createCentralPanel();
    void applyPermissions();
    void refreshDashboard();
    void loadWindowGeometry();
    void saveWindowGeometry();

    void onExit(wxCommandEvent& event);
    void onClose(wxCloseEvent& event);
    void onTrayIcon(wxTaskBarIconEvent& event);  // новый
    void onTrayMenuOpen(wxCommandEvent& event);  // новый
    void onTrayMenuExit(wxCommandEvent& event);  // новый  
    void onAbout(wxCommandEvent& event);
    void onStub(wxCommandEvent& event);
    void onMaterials(wxCommandEvent& event);
    void onModes(wxCommandEvent& event);
    void onCooling(wxCommandEvent& event);
    void onDefaults(wxCommandEvent& event);
    void onParts(wxCommandEvent& event);
    void onUsers(wxCommandEvent& event);
    void onSettings(wxCommandEvent& event);
    void onDevices(wxCommandEvent& event);
    void onDeviceProgramFinished(wxThreadEvent& event);
    void onLog(wxCommandEvent& event);
    void onImportDefaults(wxCommandEvent& event);   // новый обработчик

    void onTileTelemetry(wxCommandEvent& event);
    void onTileLoad(wxCommandEvent& event);
    void onTileStart(wxCommandEvent& event);
    void onTileStop(wxCommandEvent& event);

    void onDeviceState(wxThreadEvent& event);
    void onDeviceCommandResult(wxThreadEvent& event);
    void onRoutes(wxCommandEvent& event);

    void onHelpContents(wxCommandEvent& event);

    void updateStatusBar();

    void onDeviceError(wxThreadEvent& event);
    void onStopAlarm(wxCommandEvent& event);
    void startAlarm(bool isError, int deviceId);
    void stopAlarm();
    void updateAlarmPanel();

    User           user_;
    DeviceManager& devices_;
    DashboardPanel* dashboard_ = nullptr;
    
    wxTaskBarIcon* trayIcon_ = nullptr;
    bool           reallyExit_ = false;      // флаг «выходим по-настоящему»

    wxPanel*      alarmPanel_      = nullptr;
    wxStaticText* alarmText_       = nullptr;
    wxButton*     btnStopAlarm_    = nullptr;
    wxTimer*      alarmTimer_      = nullptr;
    wxString      alarmDevices_;     // список печей для текста
    bool          alarmPlaying_    = false;
    bool          alarmIsError_    = false;
};