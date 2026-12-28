#pragma once
#include <wx/wx.h>
#include <wx/taskbar.h>
#include <wx/sound.h>
#include <map>
#include <set>
#include <memory>
#include "data/Models.h"
#include "modbus/DeviceState.h"
#include "services/UpdateService.h"

namespace statsreport { class StatsReporter; }

class DeviceManager;
class DashboardPanel;
class PidTestController;
class WarmupScheduler;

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
        ID_DefaultRoutes,
        ID_Curves,
        ID_Exclusions,
        ID_Parts,
        ID_Routes,      // новый
        ID_Log,
        ID_Users,
        ID_Settings,
        ID_Devices,
        ID_Connections,
        ID_PidTuning,
    ID_ImportDefaults,
    ID_ExportReferences,
    ID_ExportTelemetry,
    ID_ExportRecipes,
    ID_ImportRecipes,
    ID_ExportRoutes,
    ID_ImportRoutes,
    ID_ExportSettings,
        ID_ImportSettings,
        ID_HelpContents,        // <-- должен быть здесь
        ID_History,
        ID_CheckUpdates,
        ID_TrayOpen,      // новый
        ID_TrayExit,      // новый
        ID_StopAlarm,     // новый       
        ID_WarmupArmBase  = wxID_HIGHEST + 200,   // + id печи (1..8)
        ID_WarmupStopBase = wxID_HIGHEST + 220,   // + id печи (1..8)
    };

    void createMenuBar();
    void createStatusBar();
    void createCentralPanel();
    void applyPermissions();
    void refreshDashboard();

    void onExit(wxCommandEvent& event);
    void onClose(wxCloseEvent& event);
    bool confirmAndStopPidForClose();
    void onTrayIcon(wxTaskBarIconEvent& event);  // новый
    void onTrayMenuOpen(wxCommandEvent& event);  // новый
    void onTrayMenuExit(wxCommandEvent& event);  // новый  
    void onAbout(wxCommandEvent& event);
    void onStub(wxCommandEvent& event);
    void onMaterials(wxCommandEvent& event);
    void onModes(wxCommandEvent& event);
    void onCooling(wxCommandEvent& event);
    void onDefaults(wxCommandEvent& event);
    void onDefaultRoutes(wxCommandEvent& event);
    void onCurves(wxCommandEvent& event);
    void onExclusions(wxCommandEvent& event);
    void onParts(wxCommandEvent& event);
    void onUsers(wxCommandEvent& event);
    void onSettings(wxCommandEvent& event);
    void onDevices(wxCommandEvent& event);
    void onConnections(wxCommandEvent& event);
    void onPidTuning(wxCommandEvent& event);
    void restartDevices();
    void onDeviceProgramFinished(wxThreadEvent& event);
    void onDeviceExternalCommand(wxThreadEvent& event);
    void onLog(wxCommandEvent& event);
    void onImportDefaults(wxCommandEvent& event);   // новый обработчик
    void onExportReferences(wxCommandEvent& event);
    void onExportTelemetry(wxCommandEvent& event);
    void onExportRecipes(wxCommandEvent& event);
    void onImportRecipes(wxCommandEvent& event);
    void onExportRoutes(wxCommandEvent& event);
    void onImportRoutes(wxCommandEvent& event);
    void onExportSettings(wxCommandEvent& event);
    void onImportSettings(wxCommandEvent& event);

    void onTileTelemetry(wxCommandEvent& event);
    void onTileStart(wxCommandEvent& event);
    void onTileStartFromStep(wxCommandEvent& event);
    void onTileStepEdit(wxCommandEvent& event);
    void onTileStop(wxCommandEvent& event);
    void onTileServiceChanged(wxCommandEvent& event);

    void onDeviceState(wxThreadEvent& event);
    void onDeviceCommandResult(wxThreadEvent& event);
    void onRoutes(wxCommandEvent& event);

    void onHelpContents(wxCommandEvent& event);
    void onHistory(wxCommandEvent& event);
    void onCheckUpdates(wxCommandEvent& event);
    void showPendingWhatsNew();
    void startAutoUpdateCheck();
    void onAutoCheckFinished(const updates::CheckResult& result);
    void maybeSendStats();
    void onStatsSent(bool ok);
    void finalizeUpdateInstall(const updates::Manifest& manifest,
                               const wxString& stagedExe,
                               const wxString& stagedHelpDir,
                               const wxString& stagedResourcesDir);

    void updateStatusBar();

    void onDeviceError(wxThreadEvent& event);
    void onStopAlarm(wxCommandEvent& event);
    void onLinkTick(wxTimerEvent& event);
    void onPidTick(wxTimerEvent& event);
    void onWarmupTick(wxTimerEvent& event);

    // Из-за чего сигналим. Нужно, чтобы снимать сигнал, когда причина ушла:
    // связь вернулась или прибор вышел из аварии.
    enum class AlarmKind { None, Finished, FurnaceAlarm, LinkLoss, PidFinished, PidFailed };

    void startAlarm(AlarmKind kind, int deviceId);
    void stopAlarm();
    void updateAlarmPanel();

    // Планировщик «Прогрев печи»
    void rebuildWarmupMenus();
    void updateWarmupIndicators();
    void syncWarmupUi();
    void onWarmupArmMenu(wxCommandEvent& event);
    void onWarmupStopMenu(wxCommandEvent& event);
    void onTileWarmupClicked(wxCommandEvent& event);
    void openWarmupDialog(int deviceId);
    void confirmCancelWarmup(int deviceId);
    void clearWarmupError(int deviceId);
    bool confirmWarmupForClose();
    void releaseWarmupSleep();

    User           user_;
    DeviceManager& devices_;
    DashboardPanel* dashboard_ = nullptr;
    std::unique_ptr<PidTestController> pidTest_;
    wxTimer* pidTimer_ = nullptr;
    std::unique_ptr<WarmupScheduler> warmup_;
    wxTimer* warmupTimer_ = nullptr;
    unsigned long long warmupUiRevision_ = 0;
    bool warmupSleepPrevented_ = false;
    wxMenu* partsMenu_ = nullptr;
    wxMenu* warmupMenu_ = nullptr;
    wxMenu* warmupStopMenu_ = nullptr;
    
    wxTaskBarIcon* trayIcon_ = nullptr;
    bool           reallyExit_ = false;      // флаг «выходим по-настоящему»

    wxPanel*      alarmPanel_      = nullptr;
    wxStaticText* alarmText_       = nullptr;
    wxButton*     btnStopAlarm_    = nullptr;
    wxTimer*      alarmTimer_      = nullptr;
    wxTimer*      linkTimer_       = nullptr;   // проверка «давно нет связи»
    wxString      alarmDevices_;     // список печей для текста
    bool          alarmPlaying_    = false;
    bool          alarmIsError_    = false;
    AlarmKind     alarmKind_       = AlarmKind::None;
    int           alarmDeviceId_   = 0;

    // Когда какая печь пропала (для задержки перед сигналом о потере связи)
    std::map<int, wxDateTime> offlineSince_;
    // Причина последней потери связи по печам (для журнала восстановления)
    std::map<int, wxString> lastLinkError_;
    // Оператор снял сигнал по связи — не поднимать его снова до восстановления
    std::set<int> linkAlarmMuted_;
    // Кого вообще опрашиваем (включённые печи) — чтобы не сигналить по выключенным
    std::vector<int> enabledDeviceIds_;

    // Время восстановления связи по печам (devices.recovery_sec), секунды
    std::map<int, int> recoverySec_;
    // По каким печам сигнал уже поднят — чтобы не поднимать его повторно
    std::set<int> linkAlarmed_;
    // По каким печам связь вообще была — для «Связь установлена» при запуске
    std::set<int> everConnected_;

    // Онлайн-обновления
    std::unique_ptr<updates::UpdateService> autoUpdater_;
    std::unique_ptr<statsreport::StatsReporter> statsReporter_;
    bool manualUpdateDialogOpen_ = false;
    bool exitingForUpdate_ = false;
};
