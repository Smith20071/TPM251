#pragma once
#include <wx/wx.h>
#include "data/Models.h"
#include "modbus/DeviceState.h"

class DeviceManager;
class DashboardPanel;

class MainFrame : public wxFrame {
public:
    MainFrame(const User& user, DeviceManager& devices);

    const User& currentUser() const { return user_; }

private:
    enum {
        ID_Materials = wxID_HIGHEST + 1,
        ID_Modes,
        ID_Cooling,
        ID_Defaults,
        ID_Parts,
        ID_Log,
        ID_Users,
        ID_Settings,
        ID_Devices,
        ID_ImportDefaults,
        ID_HelpContents,        // <-- должен быть здесь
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
    void onLog(wxCommandEvent& event);
    void onImportDefaults(wxCommandEvent& event);   // новый обработчик

    void onTileTelemetry(wxCommandEvent& event);
    void onTileLoad(wxCommandEvent& event);
    void onTileStart(wxCommandEvent& event);
    void onTileStop(wxCommandEvent& event);

    void onDeviceState(wxThreadEvent& event);
    void onDeviceCommandResult(wxThreadEvent& event);

    void onHelpContents(wxCommandEvent& event);

    void updateStatusBar();

    User           user_;
    DeviceManager& devices_;
    DashboardPanel* dashboard_ = nullptr;
};