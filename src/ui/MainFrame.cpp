#include "ui/MainFrame.h"
#include "ui/ProgramStepDialog.h"
#include "ui/MaterialDialog.h"
#include "ui/ModeDialog.h"
#include "ui/CoolingDialog.h"
#include "ui/DefaultDialog.h"
#include "ui/PartDialog.h"
#include "ui/UserDialog.h"
#include "ui/SettingsDialog.h"
#include "ui/DeviceDialog.h"
#include "ui/ConnectionDialog.h"
#include "ui/LogDialog.h"
#include "ui/DashboardPanel.h"
#include "ui/PartDialog.h"
#include "ui/TelemetryDialog.h"
#include "ui/ImportReferencesDialog.h"
#include "ui/ExportTelemetryDialog.h"
#include "ui/ImportRecipesDialog.h"
#include "ui/ImportRoutesDialog.h"
#include "ui/ImportSettingsDialog.h"
#include "ui/UpdateDialog.h"
#include "ui/PidSetupPanel.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"
#include "data/PartRepository.h"
#include "data/UserRepository.h"
#include "data/SettingsRepository.h"
#include "data/DeviceRepository.h"
#include "data/ConnectionRepository.h"
#include "data/TelemetryRepository.h"
#include "modbus/DeviceManager.h"
#include "services/EventLog.h"
#include "services/ReferenceImporter.h"
#include "services/ReferenceExporter.h"
#include "services/RecipeImporter.h"
#include "services/RouteImporter.h"
#include "services/SettingsExporter.h"
#include "services/SettingsImporter.h"
#include "services/UpdateInstaller.h"
#include "services/StatsReporter.h"
#include "services/UpdateInfo.h"
#include "services/PidTestController.h"
#include "services/PidTestRegistry.h"
#include "services/WarmupScheduler.h"
#include "ui/WarmupDialog.h"
#include "utils/Logger.h"
#include "utils/HelpManager.h"
#include "utils/WindowState.h"
#include "app/App.h"
#include "Version.h"
#include "BuildNumber.h"
#include "ui/AppIcon.xpm"
#include <wx/notifmsg.h>
#include <algorithm>
#include <map>
#include <set>
#include <vector>
#include <wx/display.h>
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/taskbar.h>
#include <wx/menu.h>
#include <wx/utils.h>   // для wxBell
#include <wx/stopwatch.h>
#include <wx/msw/wrapwin.h>
#include <ctime>
#include "ui/RouteDialog.h"
#include "ui/DefaultRouteDialog.h"
#include "ui/CurveDialog.h"
#include "ui/ExclusionDialog.h"
#include "data/RouteRepository.h"
#include "data/DefaultRouteRepository.h"
#include "data/DefaultRouteRepository.h"

MainFrame::MainFrame(const User& user, DeviceManager& devices)
    : wxFrame(nullptr, wxID_ANY, "HeatControl",
              wxDefaultPosition, wxSize(1200, 800))
    , user_(user)
    , devices_(devices)
{
    SetIcon(wxIcon(app_xpm));

    if (App* app = dynamic_cast<App*>(wxTheApp))
        warmup_.reset(new WarmupScheduler(app->db(), devices_));

    createMenuBar();
    createStatusBar();
    createCentralPanel();
    applyPermissions();

    // Плашка тревоги (над статусбаром)
    alarmPanel_ = new wxPanel(this);
    alarmPanel_->SetBackgroundColour(wxColour(220, 60, 60));
    wxBoxSizer* alarmSizer = new wxBoxSizer(wxHORIZONTAL);
    alarmText_ = new wxStaticText(alarmPanel_, wxID_ANY, "");
    alarmText_->SetForegroundColour(*wxWHITE);
    wxFont alarmFont = alarmText_->GetFont();
    alarmFont.SetPointSize(10);
    alarmFont.SetWeight(wxFONTWEIGHT_BOLD);
    alarmText_->SetFont(alarmFont);
    alarmSizer->Add(alarmText_, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
    btnStopAlarm_ = new wxButton(alarmPanel_, ID_StopAlarm, "Остановить сигнал");
    alarmSizer->Add(btnStopAlarm_, 0, wxALIGN_CENTER_VERTICAL | wxALL, 2);
    alarmPanel_->SetSizer(alarmSizer);
    alarmPanel_->Hide();

    // Вставляем плашку между центральной панелью и статусбаром
    wxSizer* frameSizer = GetSizer();
    if (frameSizer) {
        frameSizer->Add(alarmPanel_, 0, wxEXPAND);
    }

    alarmTimer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
        // Окончание ПИД-теста: звук стихает по длительности из настроек,
        // но информационная плашка остаётся до действия оператора —
        // он может вернуться позже и должен видеть результат.
        if (alarmKind_ == AlarmKind::PidFinished || alarmKind_ == AlarmKind::PidFailed) {
            if (alarmPlaying_) {
                wxSound::Stop();
                alarmPlaying_ = false;
            }
            return;
        }
        stopAlarm();
    }, alarmTimer_->GetId());

    // Раз в 2 секунды смотрим, не пропала ли связь с кем-то дольше порога
    linkTimer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, &MainFrame::onLinkTick, this, linkTimer_->GetId());
    linkTimer_->Start(2000);

    if (App* app = dynamic_cast<App*>(wxTheApp))
        pidTest_.reset(new PidTestController(app->db(), devices_));
    pidTimer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, &MainFrame::onPidTick, this, pidTimer_->GetId());
    pidTimer_->Start(1000);

    warmupTimer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, &MainFrame::onWarmupTick, this, warmupTimer_->GetId());
    warmupTimer_->Start(500);

    Bind(wxEVT_BUTTON, &MainFrame::onStopAlarm, this, ID_StopAlarm);
    Bind(EVT_DEVICE_ERROR, &MainFrame::onDeviceError, this);

    SetTitle(wxString::Format("HeatControl — %s%s",
        wxString::FromUTF8(user_.name),
        user_.is_admin ? " (админ)" : ""));

    Bind(EVT_DEVICE_STATE,          &MainFrame::onDeviceState,          this);
    Bind(EVT_DEVICE_COMMAND_RESULT, &MainFrame::onDeviceCommandResult, this);
    Bind(EVT_DEVICE_PROGRAM_FINISHED, &MainFrame::onDeviceProgramFinished, this);
    Bind(EVT_DEVICE_EXTERNAL_COMMAND, &MainFrame::onDeviceExternalCommand, this);
    Bind(wxEVT_CLOSE_WINDOW,        &MainFrame::onClose,                this);

    Bind(EVT_TILE_TELEMETRY_CLICKED, &MainFrame::onTileTelemetry, this);
    Bind(EVT_TILE_START_CLICKED,     &MainFrame::onTileStart,     this);
    Bind(EVT_TILE_START_FROM_STEP_CLICKED, &MainFrame::onTileStartFromStep, this);
    Bind(EVT_TILE_STEP_EDIT_REQUESTED, &MainFrame::onTileStepEdit, this);
    Bind(EVT_TILE_STOP_CLICKED,      &MainFrame::onTileStop,      this);
    Bind(EVT_TILE_SERVICE_CHANGED,   &MainFrame::onTileServiceChanged, this);
    Bind(EVT_TILE_WARMUP_CLICKED,    &MainFrame::onTileWarmupClicked, this);

    // Геометрия окна: размер и положение в базе, как у остальных окон
    WindowState::attach(this, "main", wxSize(1200, 800), wxSize(900, 600));

    // F1 в главном окне открывает содержание справки (как пункт меню).
    HelpManager::bindF1(this, "index");

    // Иконка в трее
    trayIcon_ = new wxTaskBarIcon(wxTBI_DEFAULT_TYPE);
    trayIcon_->SetIcon(wxIcon(app_xpm), "HeatControl");

    // Двойной клик по иконке — показать окно
    trayIcon_->Bind(wxEVT_TASKBAR_LEFT_DCLICK,
        [this](wxTaskBarIconEvent&) {
            Show();
            Raise();
            Iconize(false);
            RequestUserAttention(wxUSER_ATTENTION_INFO);
        });

    // Правый клик — контекстное меню
    trayIcon_->Bind(wxEVT_TASKBAR_RIGHT_UP,
        [this](wxTaskBarIconEvent&) {
            wxMenu menu;
            menu.Append(ID_TrayOpen, "Открыть HeatControl");
            menu.AppendSeparator();
            menu.Append(ID_TrayExit, "Выход");

            // Обработчики привязываем к самому меню, а не к MainFrame
            menu.Bind(wxEVT_MENU,
                [this](wxCommandEvent&) {
                    Show();
                    Raise();
                    Iconize(false);
                    RequestUserAttention(wxUSER_ATTENTION_INFO);
                }, ID_TrayOpen);

            menu.Bind(wxEVT_MENU,
                [this](wxCommandEvent&) {
                    reallyExit_ = true;
                    Close(true);
                }, ID_TrayExit);

            trayIcon_->PopupMenu(&menu);
        });

    CallAfter([this]() {
        refreshDashboard();
        updateStatusBar();
        showPendingWhatsNew();
        startAutoUpdateCheck();
        maybeSendStats();
    });
}

MainFrame::~MainFrame() {
    releaseWarmupSleep();
    if (warmupTimer_) warmupTimer_->Stop();
    if (trayIcon_) {
        trayIcon_->RemoveIcon();
        delete trayIcon_;
        trayIcon_ = nullptr;
    }
}

// ============================================================
//  Меню
// ============================================================
void MainFrame::createMenuBar() {
    wxMenuBar* mb = new wxMenuBar();

    wxMenu* fileMenu = new wxMenu();
    fileMenu->Append(ID_ExportTelemetry, "Экспорт телеметрии...");
    fileMenu->AppendSeparator();
    fileMenu->Append(ID_ExportRecipes, "Экспорт рецептов...");
    fileMenu->Append(ID_ImportRecipes, "Импорт рецептов...");
    fileMenu->Append(ID_ExportRoutes, "Экспорт технологических карт...");
    fileMenu->Append(ID_ImportRoutes, "Импорт технологических карт...");
    fileMenu->AppendSeparator();
    fileMenu->Append(ID_ExportSettings, "Экспорт настроек...");
    fileMenu->Append(ID_ImportSettings, "Импорт настроек...");
    fileMenu->AppendSeparator();
    fileMenu->Append(wxID_EXIT, "Выход\tAlt+F4");
    mb->Append(fileMenu, "&Файл");

    wxMenu* dictMenu = new wxMenu();
    dictMenu->Append(ID_Materials, "Материалы");
    dictMenu->Append(ID_Modes,     "Режимы");
    dictMenu->Append(ID_Cooling,   "Среды охлаждения");
    dictMenu->Append(ID_Defaults,  "Шаблоны рецептов");
    dictMenu->AppendSeparator();
    dictMenu->Append(ID_DefaultRoutes, "Шаблон тех. карт");
    dictMenu->Append(ID_Curves,        "Точки отпуска");
    dictMenu->Append(ID_Exclusions,    "Запрещённые зоны");
    mb->Append(dictMenu, "&Справочники");

    wxMenu* partsMenu = new wxMenu();
    partsMenu_ = partsMenu;
    partsMenu->Append(ID_Parts,  "Рецепты");
    partsMenu->Append(ID_Routes, "Технологические карты");
    partsMenu->AppendSeparator();
    warmupMenu_ = new wxMenu();
    partsMenu->AppendSubMenu(warmupMenu_, "Прогрев печи");
    warmupStopMenu_ = new wxMenu();
    partsMenu->AppendSubMenu(warmupStopMenu_, "Остановить прогрев печи");
    mb->Append(partsMenu, "&Программы");

    wxMenu* logMenu = new wxMenu();
    logMenu->Append(ID_Log,       "События");
    mb->Append(logMenu, "&Журнал");

    wxMenu* usersMenu = new wxMenu();
    usersMenu->Append(ID_Users, "Пользователи");
    mb->Append(usersMenu, "П&ользователи");

    wxMenu* settingsMenu = new wxMenu();
    settingsMenu->Append(ID_Connections,    "Интерфейсы связи");
    settingsMenu->Append(ID_Devices,        "Устройства");
    settingsMenu->Append(ID_Settings,       "Общие параметры");
    settingsMenu->Append(ID_PidTuning,      "Калибровка ПИД…");
    settingsMenu->AppendSeparator();
    settingsMenu->Append(ID_ExportReferences, "Экспорт справочников...");
    settingsMenu->Append(ID_ImportDefaults, "Загрузка справочников...");
    mb->Append(settingsMenu, "&Настройки");

    wxMenu* helpMenu = new wxMenu();
    helpMenu->Append(ID_HelpContents, "Содержание справки\tF1");
    helpMenu->Append(ID_History, "История изменений");
    helpMenu->AppendSeparator();
    helpMenu->Append(ID_CheckUpdates, "Проверить обновления...");
    helpMenu->AppendSeparator();
    helpMenu->Append(wxID_ABOUT, "О программе");
    mb->Append(helpMenu, "Спр&авка");

    SetMenuBar(mb);
    for (int id = 1; id <= 8; ++id) {
        Bind(wxEVT_MENU, &MainFrame::onWarmupArmMenu, this,
             ID_WarmupArmBase + id);
        Bind(wxEVT_MENU, &MainFrame::onWarmupStopMenu, this,
             ID_WarmupStopBase + id);
    }
    rebuildWarmupMenus();

    Bind(wxEVT_MENU, &MainFrame::onExit,      this, wxID_EXIT);
    Bind(wxEVT_MENU, &MainFrame::onAbout,     this, wxID_ABOUT);
    Bind(wxEVT_MENU, &MainFrame::onMaterials, this, ID_Materials);
    Bind(wxEVT_MENU, &MainFrame::onModes,     this, ID_Modes);
    Bind(wxEVT_MENU, &MainFrame::onCooling,   this, ID_Cooling);
    Bind(wxEVT_MENU, &MainFrame::onDefaults,  this, ID_Defaults);
    Bind(wxEVT_MENU, &MainFrame::onDefaultRoutes, this, ID_DefaultRoutes);
    Bind(wxEVT_MENU, &MainFrame::onCurves,    this, ID_Curves);
    Bind(wxEVT_MENU, &MainFrame::onExclusions, this, ID_Exclusions);
    Bind(wxEVT_MENU, &MainFrame::onParts,     this, ID_Parts);
    Bind(wxEVT_MENU, &MainFrame::onUsers,     this, ID_Users);
    Bind(wxEVT_MENU, &MainFrame::onSettings,  this, ID_Settings);
    Bind(wxEVT_MENU, &MainFrame::onDevices,   this, ID_Devices);
    Bind(wxEVT_MENU, &MainFrame::onConnections, this, ID_Connections);
    Bind(wxEVT_MENU, &MainFrame::onPidTuning, this, ID_PidTuning);
    Bind(wxEVT_MENU, &MainFrame::onImportDefaults, this, ID_ImportDefaults);
    Bind(wxEVT_MENU, &MainFrame::onExportReferences, this, ID_ExportReferences);
    Bind(wxEVT_MENU, &MainFrame::onExportTelemetry, this, ID_ExportTelemetry);
    Bind(wxEVT_MENU, &MainFrame::onExportRecipes, this, ID_ExportRecipes);
    Bind(wxEVT_MENU, &MainFrame::onImportRecipes, this, ID_ImportRecipes);
    Bind(wxEVT_MENU, &MainFrame::onExportRoutes, this, ID_ExportRoutes);
    Bind(wxEVT_MENU, &MainFrame::onImportRoutes, this, ID_ImportRoutes);
    Bind(wxEVT_MENU, &MainFrame::onExportSettings, this, ID_ExportSettings);
    Bind(wxEVT_MENU, &MainFrame::onImportSettings, this, ID_ImportSettings);
    Bind(wxEVT_MENU, &MainFrame::onHelpContents, this, ID_HelpContents);
    Bind(wxEVT_MENU, &MainFrame::onHistory, this, ID_History);
    Bind(wxEVT_MENU, &MainFrame::onCheckUpdates, this, ID_CheckUpdates);
    Bind(wxEVT_MENU, &MainFrame::onLog,       this, ID_Log);
    Bind(wxEVT_MENU, &MainFrame::onRoutes, this, ID_Routes);
}

void MainFrame::createStatusBar() {
    CreateStatusBar(3);
    const int widths[] = { 200, 300, -1 };
    SetStatusWidths(3, widths);
    SetStatusText("Подключено: 0 из 8", 0);
    SetStatusText(wxString::Format("Пользователь: %s",
        wxString::FromUTF8(user_.name)), 1);
    SetStatusText("Готово", 2);
}

void MainFrame::createCentralPanel() {
    dashboard_ = new DashboardPanel(this);

    wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(dashboard_, 1, wxEXPAND);
    SetSizer(sizer);

    // Имена печей загружаются в refreshDashboard()
}

void MainFrame::applyPermissions() {
    if (user_.is_admin) return;

    wxMenuBar* mb = GetMenuBar();
    if (!mb) return;

    // Справочники оператор только смотрит (редакторы открываются
    // в режиме просмотра), а правка и импорт — админские.
    mb->Enable(ID_ImportDefaults, false);
    mb->Enable(ID_Users,     false);
    mb->Enable(ID_Settings,  false);
    mb->Enable(ID_Connections, false);
    mb->Enable(ID_Devices,   false);
    // Калибровка ПИД включает реальный нагрев и опасна — только администратор.
    mb->Enable(ID_PidTuning, false);
}

void MainFrame::updateStatusBar() {
    const int n     = devices_.connectedCount();
    const int total = static_cast<int>(enabledDeviceIds_.size());
    SetStatusText(wxString::Format("Подключено: %d из %d", n, total), 0);
}

// ============================================================
//  Обновление состава плиток (enable=1; service влияет только на опрос)
// ============================================================
void MainFrame::refreshDashboard() {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app || !dashboard_) return;

    DeviceRepository repo(app->db());
    std::vector<Device> devs;
    if (!repo.listAll(devs)) {
        Logger::error("refreshDashboard: " + repo.lastError());
        return;
    }

    std::vector<int> tileIds;    // плитки: все печи из настроек
    std::vector<int> polledIds;  // опрашиваемые: ещё и обслуживание разрешено

    for (const auto& d : devs) {
        if (!d.enable) continue;

        dashboard_->setDeviceName(d.id, wxString::FromUTF8(d.name));
        // Плитка остаётся на месте и у необслуживаемой печи: на ней галочка,
        // которой оператор включает печь обратно.
        dashboard_->setServiceState(d.id, d.service);

        tileIds.push_back(d.id);
        if (d.service) polledIds.push_back(d.id);
    }
    dashboard_->refresh(tileIds);

    // Графики плиток: подтянуть последний час из базы. Иначе после запуска
    // программы линия начинается с нуля, хотя печь уже работала часами.
    {
        TelemetryRepository telemetry(app->db());
        const wxDateTime now = wxDateTime::Now();
        const std::string from =
            (now - wxTimeSpan::Minutes(60)).Format("%Y-%m-%d %H:%M:%S").ToStdString();
        const std::string to = now.Format("%Y-%m-%d %H:%M:%S").ToStdString();

        for (int id : tileIds) {
            std::vector<TelemetryPoint> points;
            if (!telemetry.loadRange(id, from, to, 5000, points)) {
                Logger::error("refreshDashboard: телеметрия печи " +
                              std::to_string(id) + ": " + telemetry.lastError());
                continue;
            }

            std::vector<std::pair<wxDateTime, double>> history;
            history.reserve(points.size());
            for (const auto& p : points) {
                wxDateTime t;
                t.ParseFormat(wxString::FromUTF8(p.created_at), "%Y-%m-%d %H:%M:%S");
                if (t.IsValid()) history.push_back(std::make_pair(t, p.temp));
            }
            dashboard_->preloadHistory(id, history);
        }
    }

    // Сигналим о потере связи только по печам, которые реально опрашиваются
    enabledDeviceIds_ = polledIds;

    // Время восстановления связи — своё у каждой печи
    recoverySec_.clear();
    for (const auto& d : devs)
        if (d.enable) recoverySec_[d.id] = d.recovery_sec;

    rebuildWarmupMenus();
    updateWarmupIndicators();
}

// ============================================================
//  Обработчики меню
// ============================================================
void MainFrame::onExit(wxCommandEvent&) {
    Close(true);
}

// При реальном закрытии программы активный ПИД-тест нельзя просто бросить:
// предупреждаем оператора и отправляем печи «Стоп», ждём подтверждения
// остановки (mode=0) до 8 с. Закрытие в трей процесс не завершает — тест
// продолжает работать, и этот вопрос не задаётся.
bool MainFrame::confirmAndStopPidForClose() {
    if (!pidTest_ || !pidTest_->isActive()) return true;
    const int dev = pidTest_->activeDeviceId();
    const int no = pidTest_->activeTestNo();
    const int answer = wxMessageBox(
        wxString::Format(
            "Идёт ПИД-тест №%d на печи %d.\n\n"
            "Закрытие программы прервёт тест без рекомендации. HeatControl "
            "отправит печи команду «Стоп» и попытается дождаться остановки.\n\n"
            "Закрыть программу и остановить печь?", no, dev),
        "ПИД-тест выполняется", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (answer != wxYES) return false;

    pidTest_->stopByUser(dev);   // журнал «ПИД: тест прерван» + команда Stop
    // Ждём, пока поток канала обработает команду и состояние станет mode=0.
    // События UI здесь не прокачиваем: очередь команд/состояний обрабатывается
    // потоком канала, а DeviceManager::getState читает уже обновлённый снимок.
    wxStopWatch sw;
    sw.Start();
    while (sw.Time() < 8000) {
        const DeviceState st = devices_.getState(dev);
        if (st.mode == 0) break;
        wxMilliSleep(50);
    }
    return true;
}

void MainFrame::onClose(wxCloseEvent& event) {
    Logger::info("MainFrame::onClose");

    if (alarmTimer_) alarmTimer_->Stop();
    if (alarmPlaying_) { wxSound::Stop(); alarmPlaying_ = false; }

    // Если нажали «Выход» в трее — закрываем по-настоящему
    if (reallyExit_) {
        if (!confirmAndStopPidForClose()) {
            reallyExit_ = false;
            event.Veto();
            return;
        }
        if (!confirmWarmupForClose()) {
            reallyExit_ = false;
            event.Veto();
            return;
        }
        Logger::info("onClose: выход из трея");
        Logger::info("onClose: останавливаю потоки каналов");
        devices_.stopAll();
        Logger::info("onClose: потоки остановлены, закрываю окно");
        event.Skip();
        return;
    }

    // Проверяем настройку «Действие при закрытии»
    App* app = dynamic_cast<App*>(wxTheApp);
    bool trayMode = true;   // по умолчанию — трей

    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg)) {
            trayMode = (cfg.close_action == "tray");
        }
    }

    if (trayMode) {
        // Сворачиваем в трей, не закрываем программу
        Logger::info("onClose: сворачиваю в трей");
        Hide();
        Logger::info("onClose: окно скрыто, отменяю закрытие");
        event.Veto();   // отменить закрытие

        // Первый раз — показать уведомление, чтобы пользователь знал
        static bool firstTime = true;
        if (firstTime && trayIcon_) {
            firstTime = false;
            Logger::info("onClose: показываю уведомление в трее");
            trayIcon_->ShowBalloon(
                "HeatControl",
                "Программа свёрнута в трей и продолжает работать.\n"
                "Двойной клик по иконке — открыть окно.",
                5000);
            Logger::info("onClose: уведомление показано");
        }
    } else {
        // Обычное закрытие
        if (!confirmWarmupForClose()) {
            event.Veto();
            return;
        }
        if (!confirmAndStopPidForClose()) {
            event.Veto();
            return;
        }
        Logger::info("onClose: обычное закрытие");
        Logger::info("onClose: останавливаю потоки каналов");
        devices_.stopAll();
        Logger::info("onClose: потоки остановлены, закрываю окно");
        event.Skip();
    }

    Logger::info("onClose: готово");
}

void MainFrame::onAbout(wxCommandEvent&) {
    std::string installationId;
    App* app = dynamic_cast<App*>(wxTheApp);
    if (app) {
        SettingsRepository repo(app->db());
        AppSettings cfg;
        if (repo.load(cfg)) installationId = cfg.installation_id;
    }
    const wxString idText = installationId.empty()
        ? wxString("не сформирован")
        : wxString::FromUTF8(installationId);
    wxMessageBox(
        "HeatControl\n"
        "Система управления муфельными печами\n"
        "Версия " + wxString::FromAscii(heatcontrol::kAppVersion) +
        wxString::Format(", сборка %d", heatcontrol::kBuildNumber) + "\n"
        "ID установки: " + idText + "\n\n"
        "E-mail: i.s.kuznetcov@mail.ru\n"
        "2026",
        "О программе", wxOK | wxICON_INFORMATION, this);
}

// ============================================================
//  Онлайн-обновления
// ============================================================

void MainFrame::maybeSendStats() {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    SettingsRepository repo(app->db());
    AppSettings cfg;
    if (!repo.load(cfg)) {
        Logger::error("Статистика: не удалось загрузить настройки: " +
                      wxString::FromUTF8(repo.lastError()));
        return;
    }
    if (!cfg.send_stats || cfg.installation_id.empty()) return;
    if (statsReporter_ && statsReporter_->IsBusy()) return;
    if (!statsReporter_) statsReporter_ = std::make_unique<statsreport::StatsReporter>();
    Logger::info("Статистика: отправка обезличенного отчёта");
    if (!statsReporter_->Send(cfg.installation_id, heatcontrol::kAppVersion,
            heatcontrol::kBuildNumber,
            [this](bool ok) { onStatsSent(ok); })) {
        Logger::error("Статистика: не удалось запустить отправку: " +
                      wxString::FromUTF8(statsReporter_->lastError()));
    }
}

void MainFrame::onStatsSent(bool ok) {
    if (!ok) {
        Logger::error("Статистика: отчёт не отправлен: " +
                      wxString::FromUTF8(statsReporter_ ? statsReporter_->lastError()
                                                       : std::string()));
        return;
    }
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    SettingsRepository repo(app->db());
    AppSettings cfg;
    if (!repo.load(cfg)) {
        Logger::error("Статистика: не удалось загрузить настройки после отправки: " +
                      wxString::FromUTF8(repo.lastError()));
        return;
    }
    cfg.stats_last_sent = static_cast<long long>(wxDateTime::Now().GetTicks());
    if (!repo.save(cfg))
        Logger::error("Статистика: не удалось сохранить дату отправки: " +
                      wxString::FromUTF8(repo.lastError()));
    else
        Logger::info("Статистика: отчёт отправлен");
}

void MainFrame::showPendingWhatsNew() {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository repo(app->db());
    AppSettings cfg;
    if (!repo.load(cfg)) {
        Logger::error("Обновления: не удалось загрузить настройки для «Что нового»: " +
                      wxString::FromUTF8(repo.lastError()));
        return;
    }

    const std::string cur = heatcontrol::kAppVersion;
    const std::string prevVersion = cfg.update_last_run_version;
    const int prevBuild = cfg.update_last_run_build;
    bool changed = false;

    // Обновление могло быть установлено любой версией (в том числе такой,
    // которая сама ещё не умела писать событие). Поэтому фиксируем его здесь,
    // в новой сборке, при первом запуске после замены exe.
    const bool wasUpdated =
        (!prevVersion.empty() && prevVersion != cur) ||
        (prevBuild > 0 && prevBuild != heatcontrol::kBuildNumber);
    if (wasUpdated) {
        wxString details;
        if (!prevVersion.empty() && prevBuild > 0) {
            details = wxString::Format(
                "HeatControl обновлён: %s (сборка %d) -> %s (сборка %d)",
                wxString::FromUTF8(prevVersion), prevBuild,
                wxString::FromUTF8(cur), heatcontrol::kBuildNumber);
        } else if (!prevVersion.empty()) {
            details = wxString::Format(
                "HeatControl обновлён: %s -> %s (сборка %d)",
                wxString::FromUTF8(prevVersion), wxString::FromUTF8(cur),
                heatcontrol::kBuildNumber);
        } else {
            details = wxString::Format(
                "HeatControl обновлён до версии %s, сборка %d",
                wxString::FromUTF8(cur), heatcontrol::kBuildNumber);
        }
        EventLog::write(EventType::AppUpdated, details);
    }

    if (!cfg.update_pending_version.empty() &&
        cfg.update_pending_version == cur) {
        std::vector<std::string> changes;
        if (!updates::decodeChanges(cfg.update_pending_changes, changes))
            changes.clear();
        if (!changes.empty())
            UpdateDialog::ShowWhatsNew(this, cur, changes);
        cfg.update_pending_version.clear();
        cfg.update_pending_changes.clear();
        cfg.update_last_run_version = cur;
        changed = true;
    } else {
        if (cfg.update_pending_version != cur &&
            (!cfg.update_pending_version.empty() ||
             !cfg.update_pending_changes.empty())) {
            // Ожидание относилось к другой версии (например, обновление
            // не установилось) — сбрасываем, чтобы не показать чужое.
            cfg.update_pending_version.clear();
            cfg.update_pending_changes.clear();
            changed = true;
        }
        if (cfg.update_last_run_version != cur) {
            Logger::info("Обновления: запущена версия " +
                         wxString::FromUTF8(cur) +
                         (cfg.update_last_run_version.empty()
                              ? wxString()
                              : wxString(" (ранее ") +
                                    wxString::FromUTF8(cfg.update_last_run_version) + ")"));
            cfg.update_last_run_version = cur;
            changed = true;
        }
    }

    if (cfg.update_last_run_build != heatcontrol::kBuildNumber) {
        cfg.update_last_run_build = heatcontrol::kBuildNumber;
        changed = true;
    }

    if (changed && !repo.save(cfg))
        Logger::error("Обновления: не удалось сохранить состояние «Что нового»: " +
                      wxString::FromUTF8(repo.lastError()));
}

void MainFrame::startAutoUpdateCheck() {
    if (exitingForUpdate_) return;
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository repo(app->db());
    AppSettings cfg;
    if (!repo.load(cfg)) {
        Logger::error("Обновления: не удалось загрузить настройки для автопроверки: " +
                      wxString::FromUTF8(repo.lastError()));
        return;
    }
    if (cfg.update_mode == "never") return;

    const long long now = static_cast<long long>(wxDateTime::Now().GetTicks());
    const long long week = 7LL * 24 * 60 * 60;
    if (cfg.update_mode == "weekly" && cfg.update_last_check > 0 &&
        now >= cfg.update_last_check &&
        now - cfg.update_last_check < week) {
        Logger::info("Обновления: недельный интервал ещё не прошёл");
        return;
    }

    if (autoUpdater_ && autoUpdater_->IsBusy()) return;
    if (!autoUpdater_) autoUpdater_ = std::make_unique<updates::UpdateService>();

    Logger::info(wxString("Обновления: автопроверка (режим ") +
                 wxString::FromUTF8(cfg.update_mode) + ")");
    const auto sources = updates::defaultUpdateSources(cfg.update_local_dir);
    if (!autoUpdater_->CheckForUpdate(sources, heatcontrol::kAppVersion,
            heatcontrol::kBuildNumber,
            [this](const updates::CheckResult& result) {
                onAutoCheckFinished(result);
            })) {
        Logger::error("Обновления: не удалось запустить автопроверку: " +
                      wxString::FromUTF8(autoUpdater_->lastError()));
    }
}

void MainFrame::onAutoCheckFinished(const updates::CheckResult& result) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository repo(app->db());
    AppSettings cfg;
    const long long now = static_cast<long long>(wxDateTime::Now().GetTicks());
    if (!repo.load(cfg)) {
        Logger::error("Обновления: не удалось загрузить настройки после автопроверки: " +
                      wxString::FromUTF8(repo.lastError()));
    } else if (result.ok) {
        // Неудачная проверка не должна блокировать следующий запуск
        // (особенно в режиме «раз в неделю»).
        cfg.update_last_check = now;
        if (!repo.save(cfg))
            Logger::error("Обновления: не удалось сохранить дату проверки: " +
                          wxString::FromUTF8(repo.lastError()));
    }

    if (!result.ok) {
        Logger::error("Обновления: автопроверка: " +
                      wxString::FromUTF8(result.error));
        return;
    }
    if (!result.available || result.latest.version.empty()) {
        Logger::info("Обновления: доступных обновлений нет (установлена " +
                     wxString::FromUTF8(result.currentVersion) + ")");
        return;
    }

    Logger::info("Обновления: доступна версия " +
                 wxString::FromUTF8(result.latest.version));
    if (manualUpdateDialogOpen_ || exitingForUpdate_) return;

    UpdateDialog dlg(this, updates::defaultUpdateSources(cfg.update_local_dir), result);
    if (dlg.ShowModal() == wxID_OK && dlg.InstallRequested())
        finalizeUpdateInstall(dlg.ApprovedManifest(), dlg.StagedExe(),
                              dlg.StagedHelpDir(), dlg.StagedResourcesDir());
}

void MainFrame::onCheckUpdates(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository repo(app->db());
    AppSettings cfg;
    if (!repo.load(cfg)) {
        wxMessageBox("Не удалось загрузить настройки:\n" +
                         wxString::FromUTF8(repo.lastError()),
                     "Обновления", wxOK | wxICON_ERROR, this);
        return;
    }
    manualUpdateDialogOpen_ = true;
    UpdateDialog dlg(this, updates::defaultUpdateSources(cfg.update_local_dir));
    const int rc = dlg.ShowModal();
    manualUpdateDialogOpen_ = false;

    // Ручная проверка считается последней только при успешном ответе хотя бы
    // одного источника; неудачная попытка не должна блокировать недельный режим.
    AppSettings fresh;
    if (dlg.CheckSucceeded() && repo.load(fresh)) {
        fresh.update_last_check = static_cast<long long>(wxDateTime::Now().GetTicks());
        if (!repo.save(fresh))
            Logger::error("Обновления: не удалось сохранить дату ручной проверки: " +
                          wxString::FromUTF8(repo.lastError()));
    }

    if (rc == wxID_OK && dlg.InstallRequested())
        finalizeUpdateInstall(dlg.ApprovedManifest(), dlg.StagedExe(),
                              dlg.StagedHelpDir(), dlg.StagedResourcesDir());
}

void MainFrame::finalizeUpdateInstall(const updates::Manifest& manifest,
                                      const wxString& stagedExe,
                                      const wxString& stagedHelpDir,
                                      const wxString& stagedResourcesDir) {
    if (exitingForUpdate_) return;
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    auto cleanupStaged = [&]() {
        if (!stagedExe.empty() && wxFileExists(stagedExe))
            wxRemoveFile(stagedExe);
        if (!stagedHelpDir.empty() && wxFileName::DirExists(stagedHelpDir))
            wxFileName::Rmdir(stagedHelpDir, wxPATH_RMDIR_RECURSIVE);
        if (!stagedResourcesDir.empty() && wxFileName::DirExists(stagedResourcesDir))
            wxFileName::Rmdir(stagedResourcesDir, wxPATH_RMDIR_RECURSIVE);
    };

    SettingsRepository repo(app->db());
    AppSettings cfg, oldCfg;
    if (!repo.load(cfg)) {
        wxMessageBox("Не удалось загрузить настройки для установки обновления:\n" +
                         wxString::FromUTF8(repo.lastError()),
                     "Обновление HeatControl", wxOK | wxICON_ERROR, this);
        cleanupStaged();
        return;
    }
    oldCfg = cfg;

    // Обновление перезапустит приложение и прервёт активный ПИД-тест.
    // Не запрещаем обновление, но предупреждаем и останавливаем печь.
    if (!confirmAndStopPidForClose()) {
        cleanupStaged();
        return;
    }

    cfg.update_pending_version = manifest.version;
    cfg.update_pending_changes = updates::encodeChanges(manifest.changes);
    cfg.update_last_check = static_cast<long long>(wxDateTime::Now().GetTicks());
    if (!repo.save(cfg)) {
        wxMessageBox("Не удалось сохранить настройки для установки обновления:\n" +
                         wxString::FromUTF8(repo.lastError()) +
                         "\n\nТекущая версия продолжает работать.",
                     "Обновление HeatControl", wxOK | wxICON_ERROR, this);
        cleanupStaged();
        return;
    }

    wxString error;
    if (!updates::StartUpdaterHelper(updates::CurrentExePath(), stagedExe,
                                     static_cast<unsigned long>(GetCurrentProcessId()),
                                     error, stagedHelpDir, stagedResourcesDir)) {
        repo.save(oldCfg);
        cleanupStaged();
        wxMessageBox("Не удалось запустить установку обновления:\n" + error +
                         "\n\nТекущая версия продолжает работать.",
                     "Обновление HeatControl", wxOK | wxICON_ERROR, this);
        return;
    }

    Logger::info("Обновления: запущен помощник установки версии " +
                 wxString::FromUTF8(manifest.version));
    exitingForUpdate_ = true;
    reallyExit_ = true;
    CallAfter([this]() { Close(true); });
}

void MainFrame::onStub(wxCommandEvent&) {
    wxMessageBox("В разработке", "HeatControl",
                 wxOK | wxICON_INFORMATION, this);
}

void MainFrame::onMaterials(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    MaterialRepository repo(app->db());
    MaterialDialog dlg(this, repo, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onModes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    ModeRepository repo(app->db());
    ModeDialog dlg(this, repo, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onCooling(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    CoolingRepository repo(app->db());
    CoolingDialog dlg(this, repo, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onDefaults(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    DefaultRepository  repo(app->db());
    MaterialRepository materials(app->db());
    ModeRepository     modes(app->db());
    CoolingRepository  cooling(app->db());
    DefaultDialog dlg(this, repo, materials, modes, cooling, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onDefaultRoutes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    DefaultRouteRepository repo(app->db());
    DefaultRepository      defaults(app->db());
    MaterialRepository     materials(app->db());

    // Оператор может смотреть, менять — только админ
    DefaultRouteDialog dlg(this, repo, defaults, materials, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onCurves(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    CurveRepository    repo(app->db());
    MaterialRepository materials(app->db());
    ModeRepository     modes(app->db());

    // Оператор может смотреть, менять — только админ
    CurveDialog dlg(this, repo, materials, modes, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onExclusions(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    ExclusionRepository repo(app->db());
    MaterialRepository  materials(app->db());
    ModeRepository      modes(app->db());

    // Оператор может смотреть, менять — только админ
    ExclusionDialog dlg(this, repo, materials, modes, user_.is_admin);
    dlg.ShowModal();
}

void MainFrame::onParts(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    PartRepository     repo(app->db());
    MaterialRepository materials(app->db());
    ModeRepository     modes(app->db());
    CoolingRepository  cooling(app->db());
    DefaultRepository  defaults(app->db());
    CurveRepository    curves(app->db());
    ExclusionRepository exclusions(app->db());

    // Печи для загрузки рецепта: включены в настройках и обслуживаются
    // (галочка на плитке). Подключение — через интерфейс связи, host не критерий.
    std::vector<Device> furnaces;
    {
        DeviceRepository dr(app->db());
        std::vector<Device> all;
        if (dr.listAll(all))
            for (const auto& d : all)
                if (d.enable && d.service) furnaces.push_back(d);
    }

    PartDialog dlg(this, repo, materials, modes, cooling, defaults,
                   true, 0, 0, 0, 0.0, 0, 0, &curves, &exclusions, &devices_, furnaces);
    dlg.SetTitle("Список рецептов");
    if (dlg.ShowModal() != wxID_OK) return;
    if (dlg.selectedDeviceId() <= 0) return;

    DeviceCommand cmd;
    cmd.type  = CommandType::LoadProgram;
    cmd.slot  = dlg.selectedSlot();
    cmd.t_scl = 0;
    cmd.steps = dlg.selectedPart().steps;

    Logger::info(wxString::Format(
        "Отправка LoadProgram в печь %d: рецепт '%s', слот %d, шагов %d",
        dlg.selectedDeviceId(), wxString::FromUTF8(dlg.selectedPart().name),
        cmd.slot, static_cast<int>(cmd.steps.size())));

    EventLog::write(EventType::ProgramLoaded,
        wxString::Format("Устройство %d, программа %d: '%s'",
            dlg.selectedDeviceId(), cmd.slot,
            wxString::FromUTF8(dlg.selectedPart().name)),
        dlg.selectedDeviceId());

    devices_.sendCommand(dlg.selectedDeviceId(), cmd);
}

void MainFrame::onUsers(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    UserRepository repo(app->db());
    UserDialog dlg(this, repo, user_);
    dlg.ShowModal();
}

void MainFrame::onSettings(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    SettingsRepository repo(app->db());
    SettingsDialog dlg(this, repo);
    const int rc = dlg.ShowModal();
    // Перезапуск нужен только после сохранения и только если изменились
    // параметры опроса: остальные настройки не меняют работу каналов.
    if (rc == wxID_OK && dlg.PollingChanged()) {
        if (pidTest_ && pidTest_->isActive())
            SetStatusText("Настройки опроса изменятся после завершения ПИД-теста", 2);
        else
            restartDevices();
    }
}

void MainFrame::onDevices(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    DeviceRepository     repo(app->db());
    ConnectionRepository connections(app->db());
    DeviceDialog dlg(this, repo, connections, pidTest_.get(), &devices_, &app->db(), user_.is_admin);
    dlg.ShowModal();

    // Во время активного ПИД-теста каналы не перезапускаем: тест должен
    // продолжиться. Сохранённые настройки применятся при следующем запуске/изменении.
    if (dlg.Changed() && !(pidTest_ && pidTest_->isActive()))
        restartDevices();
    else if (dlg.Changed())
        SetStatusText("Изменения применятся после завершения ПИД-теста", 2);
}

void MainFrame::onConnections(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    ConnectionRepository repo(app->db());
    ConnectionDialog dlg(this, repo);
    dlg.ShowModal();

    // Перезапускаем опрос только если интерфейсы действительно менялись.
    // Просто закрыть окно (Escape/«Закрыть») — не повод переподключаться.
    if (dlg.Changed()) {
        if (pidTest_ && pidTest_->isActive())
            SetStatusText("Изменения интерфейсов применятся после завершения ПИД-теста", 2);
        else
            restartDevices();
    }
}

void MainFrame::onPidTuning(wxCommandEvent&) {
    if (!user_.is_admin) {
        wxMessageBox("Калибровка ПИД доступна только администратору.",
                     "Калибровка ПИД", wxOK | wxICON_WARNING, this);
        return;
    }
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app || !pidTest_) return;
    PidTuneDialog dlg(this, 0, pidTest_.get(), &devices_, &app->db());
    dlg.ShowModal();
}

// Перезапустить опрос всех печей по текущим настройкам и устройствам
void MainFrame::restartDevices() {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository settingsRepo(app->db());
    AppSettings cfg;
    settingsRepo.load(cfg);

    ConnectionRepository connRepo(app->db());
    DeviceRepository     deviceRepo(app->db());

    std::vector<Connection> conns;
    std::vector<Device>     devs;
    if (!connRepo.listAll(conns))   conns.clear();
    if (!deviceRepo.listAll(devs))  devs.clear();

    // Опрашиваем только печи, которые включены в настройках и разрешены
    // к обслуживанию галочкой на плитке: выключенная печь не должна ни
    // занимать линию таймаутами, ни поднимать тревогу.
    std::vector<Device> polled;
    for (const auto& d : devs)
        if (d.enable && d.service) polled.push_back(d);

    // Поток — на канал связи; печи на канале различаются адресом
    devices_.configure(conns, polled, cfg.poll_interval_sec, cfg.read_attempts);

    Logger::info(wxString::Format(
        "Опрос перезапущен: каналов %d, печей на опросе %d",
        static_cast<int>(conns.size()), static_cast<int>(polled.size())));

    // Обновить состав плиток (могли включить/выключить печь)
    refreshDashboard();
    updateStatusBar();
}

void MainFrame::onLog(wxCommandEvent&) {
    LogDialog dlg(this);
    dlg.ShowModal();
}

// ============================================================
//  События плиток (пока заглушки — диалоги будут следующими шагами)
// ============================================================
void MainFrame::onTileTelemetry(wxCommandEvent& event) {
    int id = event.GetInt();
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    // Имя печи — из репозитория
    wxString devName = wxString::Format("Печь %d", id);
    {
        DeviceRepository dr(app->db());
        Device d;
        if (dr.getById(id, d))
            devName = wxString::FromUTF8(d.name);
    }

    TelemetryRepository repo(app->db());
    TelemetryDialog dlg(this, repo, app->db(), id, devName);
    dlg.ShowModal();
}

void MainFrame::onTileStart(wxCommandEvent& event) {
    int id = event.GetInt();

    if (pidTest_ && pidTest_->isActiveFor(id)) {
        wxMessageBox("На этой печи выполняется ПИД-тест. Остановите его, "
                     "прежде чем запускать обычную программу.",
                     "Подбор ПИД", wxOK | wxICON_INFORMATION, this);
        return;
    }

    // Номер программы передаёт кнопка «Старт N» на плитке
    const int slot = static_cast<int>(event.GetExtraLong());
    if (slot < 1 || slot > 3) {
        wxMessageBox("Не удалось определить номер программы.", "Запуск программы",
                     wxOK | wxICON_WARNING, this);
        return;
    }

    // Простое подтверждение (confirm_start в настройках)
    App* app = dynamic_cast<App*>(wxTheApp);
    bool needConfirm = true;
    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg)) needConfirm = cfg.confirm_start;
    }

    if (needConfirm) {
        int r = wxMessageBox(
            wxString::Format("Запустить программу %d на печи %d?", slot, id),
            "Подтверждение", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
        if (r != wxYES) return;
    }

    if (alarmPlaying_) {
        stopAlarm();
    }

    DeviceCommand cmd;
    cmd.type = CommandType::Start;
    cmd.slot = slot;
    cmd.start_step = 1;
    devices_.sendCommand(id, cmd);

    Logger::info(wxString::Format(
        "Отправлена команда Start в печь %d: программа %d", id, slot));
}

// Запуск с шага, выбранного правым кликом по ячейке программы.
// Нижние кнопки «Старт 1/2/3» по-прежнему всегда начинают с первого шага.
void MainFrame::onTileStartFromStep(wxCommandEvent& event) {
    const int id = event.GetInt();
    if (pidTest_ && pidTest_->isActiveFor(id)) {
        wxMessageBox("На этой печи выполняется ПИД-тест. Остановите его, "
                     "прежде чем запускать обычную программу.",
                     "Подбор ПИД", wxOK | wxICON_INFORMATION, this);
        return;
    }
    const long packed = event.GetExtraLong();
    const int slot = static_cast<int>(packed / 10);
    const int startStep = static_cast<int>(packed % 10);
    if (slot < 1 || slot > 3 || startStep < 1 || startStep > 5) {
        wxMessageBox("Не удалось определить программу и шаг для запуска.",
                     "Запуск с шага", wxOK | wxICON_WARNING, this);
        return;
    }

    // Окончательно режим проверит поток канала перед записью. Здесь
    // показываем диалог только для актуального состояния из опроса.
    const DeviceState st = devices_.getState(id);
    if (!st.connected || (st.mode != 0 && st.mode != 3)) {
        wxMessageBox(
            "Запуск с шага доступен только при связи с печью и в режимах "
            "«Стоп» или «Завершено».\n\nЕсли печь работает, сначала "
            "остановите её кнопкой «Стоп».",
            "Запуск с шага", wxOK | wxICON_INFORMATION, this);
        return;
    }

    const Step* chosen = nullptr;
    if (slot >= 1 && slot <= 3) {
        for (const auto& s : st.slotSteps[slot - 1]) {
            if (s.number == startStep) {
                chosen = &s;
                break;
            }
        }
    }
    if (!chosen || chosen->temp <= 0) {
        wxMessageBox(
            wxString::Format("Шаг %d программы %d не задан в приборе.",
                             startStep, slot),
            "Запуск с шага", wxOK | wxICON_WARNING, this);
        return;
    }

    wxString text = wxString::Format(
        "Запустить программу %d на печи %d с шага %d?\n\n"
        "Шаг %d: %d °C, нагрев %d мин, выдержка %d мин.\n"
        "Текущая температура печи: %.1f °C.",
        slot, id, startStep, startStep, chosen->temp, chosen->rate_min,
        chosen->hold_min, st.temperature);

    if (startStep > 1) {
        text += wxString::Format(
            "\n\nШаги 1–%d выполнены не будут — начнётся сразу шаг %d.",
            startStep - 1, startStep);
    }
    if (st.step > startStep) {
        text += wxString::Format(
            "\n\nЭто откат: ранее прибор был на шаге %d, теперь выполнение "
            "начнётся с шага %d.", st.step, startStep);
    }
    if (st.temperature > chosen->temp) {
        text += "\n\nВнимание: текущая температура выше уставки выбранного шага.";
    }
    if (st.mode == 3) {
        text += "\n\nПрибор в состоянии «Завершено»: состояние будет сброшено "
                "перед пуском.";
    }
    text += wxString::Format(
        "\n\nПрограмма начнёт выполнение с начала шага %d. Время, уже "
        "отработанное ранее, не восстанавливается.", startStep);

    // Для запуска по ПКМ подтверждение обязательно всегда, независимо от
    // общей настройки confirm_start: это может быть откат или пропуск шагов.
    const int r = wxMessageBox(text, "Запуск с шага",
        wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (r != wxYES) return;

    if (alarmPlaying_) stopAlarm();

    DeviceCommand cmd;
    cmd.type = CommandType::Start;
    cmd.slot = slot;
    cmd.start_step = startStep;
    devices_.sendCommand(id, cmd);

    Logger::info(wxString::Format(
        "Отправлена команда Start в печь %d: программа %d, с шага %d",
        id, slot, startStep));
}

void MainFrame::onTileStepEdit(wxCommandEvent& event) {
    if (!user_.is_admin) {
        wxMessageBox("Изменять шаги программы может только администратор.",
                     "Шаг программы", wxOK | wxICON_WARNING, this);
        return;
    }
    const int id = event.GetInt();
    const long packed = event.GetExtraLong();
    const int op = static_cast<int>(packed / 100);
    const int slot = static_cast<int>((packed / 10) % 10);
    const int step = static_cast<int>(packed % 10);
    if (slot < 1 || slot > 3 || step < 1 || step > 5 || op < 1 || op > 4) return;
    if (pidTest_ && pidTest_->isActiveFor(id)) {
        wxMessageBox("На этой печи выполняется калибровка ПИД. Остановите её, "
                     "прежде чем изменять шаги программы.",
                     "Шаг программы", wxOK | wxICON_INFORMATION, this);
        return;
    }
    const DeviceState st = devices_.getState(id);
    if (!st.connected || st.mode != 0) {
        wxMessageBox("Изменять шаги можно только при связи с печью и в режиме «Стоп».\n"
                     "Если печь в «Работа» или «Завершено», сначала остановите её.",
                     "Шаг программы", wxOK | wxICON_INFORMATION, this);
        return;
    }
    std::vector<Step> steps(5);
    for (int i = 0; i < 5; ++i) {
        steps[i].number = i + 1;
        if (slot >= 1 && slot <= 3) {
            for (const auto& s : st.slotSteps[slot - 1])
                if (s.number == i + 1) { steps[i] = s; steps[i].number = i + 1; break; }
        }
    }
    const int idx = step - 1;
    const bool configured = steps[idx].temp > 0;
    Step edited;
    if (op == 1) {
        if (!configured) return;
        ProgramStepDialog dlg(this, slot, step, steps[idx], false);
        if (dlg.ShowModal() != wxID_OK) return;
        edited = dlg.result();
        steps[idx] = edited;
    } else if (op == 2) {
        if (!configured) return;
        const Step old = steps[idx];
        wxString q = wxString::Format(
            "Удалить шаг %d из ПРГ %d?\n\nШаг %d: %d °C, нагрев %d мин, выдержка %d мин.\n\n"
            "Последующие шаги сдвинутся на один вверх, шаг 5 освободится.",
            step, slot, step, old.temp, old.rate_min, old.hold_min);
        if (wxMessageBox(q, "Удалить шаг", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
            return;
        for (int i = idx; i < 4; ++i) steps[i] = steps[i + 1];
        steps[4] = Step();
    } else if (op == 3) {
        if (!configured) return;
        if (steps[4].temp > 0) {
            wxMessageBox("Все пять шагов заняты. Чтобы вставить шаг, сначала удалите один из них.",
                         "Добавить шаг", wxOK | wxICON_INFORMATION, this);
            return;
        }
        Step initial; initial.number = step; initial.temp = idx > 0 ? steps[idx - 1].temp : steps[idx].temp;
        initial.rate_min = 10; initial.hold_min = 10;
        ProgramStepDialog dlg(this, slot, step, initial, true);
        if (dlg.ShowModal() != wxID_OK) return;
        edited = dlg.result();
        wxString q = wxString::Format(
            "Вставить новый шаг %d перед шагом %d?\n\nПрежние шаги %d…4 сдвинутся на один вниз.\n"
            "Новый шаг: %d °C, нагрев %d мин, выдержка %d мин.",
            step, step, step, edited.temp, edited.rate_min, edited.hold_min);
        if (wxMessageBox(q, "Добавить шаг", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
            return;
        for (int i = 4; i > idx; --i) steps[i] = steps[i - 1];
        steps[idx] = edited;
    } else if (op == 4) {
        if (configured) return;
        Step initial; initial.number = step; initial.temp = idx > 0 ? steps[idx - 1].temp : 100;
        initial.rate_min = 10; initial.hold_min = 10;
        ProgramStepDialog dlg(this, slot, step, initial, true);
        if (dlg.ShowModal() != wxID_OK) return;
        edited = dlg.result();
        steps[idx] = edited;
    }
    for (int i = 0; i < 5; ++i) steps[i].number = i + 1;
    wxString summary;
    for (int i = 0; i < 5; ++i) {
        if (steps[i].temp > 0)
            summary += wxString::Format("  Шаг %d: %d °C, выход %d мин, выдержка %d мин\n",
                                        i + 1, steps[i].temp, steps[i].rate_min, steps[i].hold_min);
        else summary += wxString::Format("  Шаг %d: пусто\n", i + 1);
    }
    wxString q = wxString::Format(
        "Записать изменения в ПРГ %d печи %d?\n\n%s\n"
        "Прибор остановлен; после записи будет выбран ПРГ %d. Запуск программы не выполняется.",
        slot, id, summary, slot);
    if (wxMessageBox(q, "Шаг программы", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
        return;
    DeviceCommand cmd;
    cmd.type = CommandType::LoadProgram;
    cmd.slot = slot;
    cmd.start_step = 1;
    cmd.t_scl = 0;
    cmd.steps = steps;
    devices_.sendCommand(id, cmd);
    EventLog::write(EventType::DeviceUpdated,
        wxString::Format("ПРГ %d, шаг %d: изменение шагов программы (операция %d); %s",
                         slot, step, op, summary), id);
    Logger::info(wxString::Format("Запись шагов ПРГ %d в печь %d (операция %d, шаг %d)",
                                  slot, id, op, step));
}

void MainFrame::onTileStop(wxCommandEvent& event) {
    int id = event.GetInt();

    if (pidTest_ && pidTest_->isActiveFor(id)) {
        const int r = wxMessageBox(
            wxString::Format("Остановить ПИД-тест на печи %d?\n"
                             "Тест будет прерван без рекомендации.", id),
            "Подбор ПИД", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
        if (r == wxYES) pidTest_->stopByUser(id);
        return;
    }

    int r = wxMessageBox(
        wxString::Format("Остановить программу на печи %d?", id),
        "Подтверждение", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (r != wxYES) return;

    DeviceCommand cmd;
    cmd.type = CommandType::Stop;
    devices_.sendCommand(id, cmd);
    Logger::info(wxString::Format("Отправлена команда Stop в печь %d", id));
}

// Выключатель «Включена / Отключена» на плитке.
// Это НЕ настройка устройства: печь остаётся в системе и на главном окне,
// но перестаёт опрашиваться, тревожить потерей связи и предлагаться
// для загрузки программ. Флаг хранится в базе (devices.service).
static wxString deviceModeText(int mode) {
    switch (mode) {
    case 0: return "Стоп";
    case 1: return "Работа";
    case 2: return "Авария";
    case 3: return "Завершено";
    case 7: return "Настройка";
    default: return wxString::Format("режим %d", mode);
    }
}

void MainFrame::onTileServiceChanged(wxCommandEvent& event) {
    const int  id = event.GetInt();
    const bool on = event.GetExtraLong() != 0;

    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    if (!on && pidTest_ && pidTest_->isActiveFor(id)) {
        wxMessageBox("Сначала остановите ПИД-тест на этой печи.", "Подбор ПИД",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }

    DeviceRepository repo(app->db());
    Device d;
    if (!repo.getById(id, d)) return;
    if (d.service == on) return;   // ничего не изменилось

    // Печь в работе: выключить обслуживание можно, но осознанно.
    // Программа в приборе продолжает выполняться - просто программа
    // перестанет за ней следить.
    if (!on) {
        const DeviceState st = devices_.getState(id);
        if (st.connected && st.mode != 0) {
            const int r = wxMessageBox(
                wxString::Format(
                    "Печь %d сейчас в работе (%s).\n\n"
                    "Перестать её обслуживать? Программа в приборе продолжит "
                    "выполняться, но HeatControl перестанет её опрашивать: "
                    "не будет ни графика, ни тревоги о завершении.",
                    id, deviceModeText(st.mode)),
                "Обслуживание печи", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
            if (r != wxYES) {
                if (dashboard_) dashboard_->setServiceState(id, true);
                return;
            }
        }
    }

    if (!repo.setService(id, on)) {
        wxMessageBox("Не удалось сохранить настройку обслуживания:\n" +
                     wxString::FromUTF8(repo.lastError()),
                     "Печь", wxOK | wxICON_ERROR, this);
        // Вернуть галочку в прежнее положение
        if (dashboard_) dashboard_->setServiceState(id, d.service);
        return;
    }

    EventLog::write(EventType::DeviceServiceChanged,
        on ? wxString("Обслуживание разрешено: устройство опрашивается")
           : wxString("Обслуживание запрещено: устройство не опрашивается"),
        id);

    // Печь выключили - её потеря связи больше не событие
    offlineSince_.erase(id);
    lastLinkError_.erase(id);
    linkAlarmed_.erase(id);
    linkAlarmMuted_.erase(id);
    if (dashboard_) dashboard_->setLinkRecovery(id, false, false, 0, wxDateTime());
    if (alarmPlaying_ && alarmDeviceId_ == id) stopAlarm();

    // Перезапуск опроса без этой печи (или с ней) и обновление плиток
    restartDevices();
}

// ============================================================
//  Планировщик «Прогрев печи»
// ============================================================

static wxString warmupFmtTs(long long ticks) {
    if (ticks <= 0) return wxString("—");
    return wxDateTime(static_cast<time_t>(ticks)).Format("%d.%m.%Y %H:%M");
}

static wxString warmupFmtDuration(long long seconds) {
    if (seconds < 0) seconds = 0;
    const long h = static_cast<long>(seconds / 3600);
    const long m = static_cast<long>((seconds % 3600) / 60);
    if (h > 0) return wxString::Format("%ld ч %ld мин", h, m);
    if (m > 0) return wxString::Format("%ld мин", m);
    return wxString("меньше минуты");
}

void MainFrame::releaseWarmupSleep() {
#ifdef __WXMSW__
    if (warmupSleepPrevented_) {
        SetThreadExecutionState(ES_CONTINUOUS);
        warmupSleepPrevented_ = false;
    }
#endif
}

void MainFrame::rebuildWarmupMenus() {
    if (!warmupMenu_ || !warmupStopMenu_) return;
    auto clearMenu = [](wxMenu* m) {
        while (m->GetMenuItemCount() > 0) {
            wxMenuItem* it = m->FindItemByPosition(0);
            if (!it || !m->Destroy(it)) break;
        }
    };
    clearMenu(warmupMenu_);
    clearMenu(warmupStopMenu_);

    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    DeviceRepository repo(app->db());
    std::vector<Device> devs;
    if (!repo.listAll(devs)) return;

    int shown = 0;
    for (const auto& d : devs) {
        if (!d.enable) continue;
        wxString name = wxString::FromUTF8(d.name);
        if (name.empty()) name = wxString::Format("Печь %d", d.id);
        warmupMenu_->Append(ID_WarmupArmBase + d.id, name);
        warmupStopMenu_->Append(ID_WarmupStopBase + d.id, name);
        const bool active = warmup_ && warmup_->isActive(d.id);
        warmupStopMenu_->Enable(ID_WarmupStopBase + d.id, active);
        ++shown;
    }
    if (shown == 0) {
        const int id1 = wxWindow::NewControlId();
        warmupMenu_->Append(id1, "Нет включённых печей");
        warmupMenu_->Enable(id1, false);
        const int id2 = wxWindow::NewControlId();
        warmupStopMenu_->Append(id2, "Нет включённых печей");
        warmupStopMenu_->Enable(id2, false);
    }
}

void MainFrame::updateWarmupIndicators() {
    if (!dashboard_ || !warmup_) return;
    std::map<int, WarmupTask> byId;
    for (const auto& t : warmup_->listTasks()) byId[t.device_id] = t;

    const long long now = static_cast<long long>(std::time(nullptr));
    for (int id = 1; id <= 8; ++id) {
        auto it = byId.find(id);
        if (it == byId.end()) {
            dashboard_->setWarmupState(id, 0,
                "Прогрев не запланирован.\nНажмите, чтобы настроить.");
            continue;
        }
        const WarmupTask& t = it->second;
        if (t.status == "error") {
            dashboard_->setWarmupState(id, 2,
                "Прогрев печи не запущен:\n" + wxString::FromUTF8(t.message) +
                "\n\nНажмите, чтобы закрыть сообщение.");
            continue;
        }
        const long long extraEnd =
            t.ready_at + static_cast<long long>(t.extra_min) * 60;
        if (t.status == "armed") {
            const wxString tip = wxString::Format(
                "Планировщик прогрева печи запущен.\n"
                "Старт: %s (через %s)\nГотовность: %s\nДоп. подогрев до: %s\n"
                "Слот: ПРГ %d\n\nНажмите, чтобы отключить.",
                warmupFmtTs(t.start_at),
                warmupFmtDuration(t.start_at - now),
                warmupFmtTs(t.ready_at), warmupFmtTs(extraEnd), t.slot);
            dashboard_->setWarmupState(id, 1, tip);
        } else if (t.status == "starting") {
            const int rec = warmup_->recoverySec(id);
            const wxString tip = wxString::Format(
                "Идёт окно запуска планового прогрева.\n"
                "Старт: %s\nОжидание связи или повторная попытка "
                "(окно %d с).\nГотовность: %s\n\nНажмите, чтобы отключить.",
                warmupFmtTs(t.start_at), rec, warmupFmtTs(t.ready_at));
            dashboard_->setWarmupState(id, 1, tip);
        } else if (t.status == "running") {
            const DeviceState st = devices_.getState(id);
            wxString stepText;
            if (st.connected) {
                if (st.step == 1) {
                    stepText = wxString::Format(
                        "Шаг 1/2 — выход на %d °C.", t.temp);
                } else if (st.step == 2) {
                    stepText = wxString::Format(
                        "Шаг 2/2 — подогрев после готовности, осталось %s.",
                        warmupFmtDuration(extraEnd - now));
                } else {
                    stepText = wxString::Format("Выполняется шаг %d.", st.step);
                }
            } else {
                stepText = "Связь с печью потеряна — ждём восстановления.";
            }
            const wxString tip = wxString::Format(
                "Идёт плановый прогрев печи.\n%s\nГотовность: %s\n"
                "Доп. подогрев до: %s\n\nНажмите, чтобы остановить печь "
                "и отключить планировщик.",
                stepText, warmupFmtTs(t.ready_at), warmupFmtTs(extraEnd));
            dashboard_->setWarmupState(id, 1, tip);
        } else {
            dashboard_->setWarmupState(id, 0,
                "Прогрев не запланирован.\nНажмите, чтобы настроить.");
        }
    }
}

void MainFrame::syncWarmupUi() {
    if (!warmup_) return;
    if (warmup_->revision() != warmupUiRevision_) {
        warmupUiRevision_ = warmup_->revision();
        rebuildWarmupMenus();
    }
    updateWarmupIndicators();
}

void MainFrame::onWarmupTick(wxTimerEvent&) {
    if (!warmup_) return;
    warmup_->tick();
    WarmupScheduler::Notice n;
    while (warmup_->takeNotice(n)) {
        SetStatusText(n.text, 2);
        Logger::info(wxString("Warmup: ") + n.text);
        if (n.error && trayIcon_) {
            trayIcon_->ShowBalloon("HeatControl — прогрев печи", n.text, 10000);
        }
    }
    syncWarmupUi();

    const bool active = warmup_->hasAnyActive();
#ifdef __WXMSW__
    if (active && !warmupSleepPrevented_) {
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
        warmupSleepPrevented_ = true;
    } else if (!active && warmupSleepPrevented_) {
        SetThreadExecutionState(ES_CONTINUOUS);
        warmupSleepPrevented_ = false;
    }
#endif
}

void MainFrame::onWarmupArmMenu(wxCommandEvent& event) {
    openWarmupDialog(event.GetId() - ID_WarmupArmBase);
}

void MainFrame::onWarmupStopMenu(wxCommandEvent& event) {
    confirmCancelWarmup(event.GetId() - ID_WarmupStopBase);
}

void MainFrame::onTileWarmupClicked(wxCommandEvent& event) {
    const int id = event.GetInt();
    WarmupTask t;
    if (!warmup_ || !warmup_->getTask(id, t)) {
        openWarmupDialog(id);
        return;
    }
    if (t.status == "error") {
        clearWarmupError(id);
        return;
    }
    confirmCancelWarmup(id);
}

void MainFrame::openWarmupDialog(int deviceId) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app || !warmup_) return;
    if (deviceId < 1 || deviceId > 8) return;
    if (pidTest_ && pidTest_->isActiveFor(deviceId)) {
        wxMessageBox("На этой печи выполняется калибровка ПИД. Сначала "
                     "завершите её.", "Прогрев печи",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    WarmupTask existing;
    const bool hasTask = warmup_->getTask(deviceId, existing);
    if (hasTask && existing.status != "armed" && existing.status != "error") {
        wxMessageBox("Прогрев этой печи уже запускается или идёт.\n"
                     "Дождитесь завершения или остановите его.",
                     "Прогрев печи", wxOK | wxICON_INFORMATION, this);
        return;
    }
    DeviceRepository repo(app->db());
    Device d;
    if (!repo.getById(deviceId, d)) {
        wxMessageBox("Не удалось прочитать настройки печи.",
                     "Прогрев печи", wxOK | wxICON_ERROR, this);
        return;
    }
    wxString devName = wxString::FromUTF8(d.name);
    if (devName.empty()) devName = wxString::Format("Печь %d", deviceId);
    WarmupDialog dlg(this, devName, d,
                     (hasTask && existing.status == "armed") ? &existing : nullptr);
    if (dlg.ShowModal() != wxID_OK) return;
    const WarmupDialogResult r = dlg.result();
    if (r.action == WarmupDialogAction::None) return;

    d.warmup_temp = r.temp;
    d.warmup_ramp_min = r.rampMin;
    d.warmup_hold_min = r.holdMin;
    d.warmup_extra_min = r.extraMin;
    d.warmup_slot = r.slot;
    d.warmup_ready_min = r.readyMinOfDay;
    if (!repo.update(d)) {
        wxMessageBox("Не удалось сохранить параметры прогрева:\n" +
                         wxString::FromUTF8(repo.lastError()),
                     "Прогрев печи", wxOK | wxICON_ERROR, this);
        return;
    }

    if (r.action == WarmupDialogAction::Save) {
        if (hasTask && existing.status == "armed") {
            SetStatusText(wxString::Format(
                "Печь %d: параметры прогрева сохранены; взведённое задание "
                "не изменено", deviceId), 2);
        } else {
            SetStatusText(wxString::Format(
                "Печь %d: параметры прогрева сохранены", deviceId), 2);
        }
        syncWarmupUi();
        return;
    }

    WarmupTask task;
    task.device_id = deviceId;
    task.slot = r.slot;
    task.temp = r.temp;
    task.ramp_min = r.rampMin;
    task.hold_min = r.holdMin;
    task.extra_min = r.extraMin;
    task.start_at = r.startAt;
    task.ready_at = r.readyAt;
    wxString err;
    if (!warmup_->arm(task, err)) {
        wxMessageBox(err, "Прогрев печи", wxOK | wxICON_WARNING, this);
        return;
    }
    syncWarmupUi();
}

void MainFrame::confirmCancelWarmup(int deviceId) {
    if (!warmup_) return;
    WarmupTask t;
    if (!warmup_->getTask(deviceId, t)) return;
    if (t.status == "error") {
        clearWarmupError(deviceId);
        return;
    }
    if (!t.isActive()) return;
    const bool running = (t.status == "running" || t.status == "starting");
    const wxString question = running
        ? wxString::Format("Идёт прогрев печи %d.\n\n"
                           "Остановить печь и отключить планировщик прогрева?",
                           deviceId)
        : wxString::Format("Отключить планировщик прогрева печи %d?", deviceId);
    if (wxMessageBox(question, "Прогрев печи",
                     wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES)
        return;

    if (running) {
        DeviceCommand cmd;
        cmd.type = CommandType::Stop;
        devices_.sendCommand(deviceId, cmd);
    }
    warmup_->cancel(deviceId, running
        ? "прогрев остановлен, планировщик отключён"
        : "планировщик прогрева отключён");
    syncWarmupUi();
}

void MainFrame::clearWarmupError(int deviceId) {
    if (!warmup_) return;
    WarmupTask t;
    if (!warmup_->getTask(deviceId, t) || t.status != "error") return;
    wxMessageBox("Прогрев печи не запущен:\n" + wxString::FromUTF8(t.message),
                 "Прогрев печи", wxOK | wxICON_WARNING, this);
    warmup_->clearError(deviceId);
    syncWarmupUi();
}

bool MainFrame::confirmWarmupForClose() {
    if (!warmup_) return true;
    wxString lines;
    bool any = false;
    for (const auto& t : warmup_->listTasks()) {
        if (!t.isActive()) continue;
        any = true;
        const wxString what = (t.status == "running")
            ? wxString("идёт прогрев")
            : ((t.status == "starting") ? wxString("окно запуска") : wxString("взведено"));
        lines += wxString::Format("Печь %d: %s, старт %s, готовность %s\n",
                                  t.device_id, what, warmupFmtTs(t.start_at),
                                  warmupFmtTs(t.ready_at));
    }
    if (!any) return true;
    return wxMessageBox(
        "Есть активные задания планировщика прогрева печи:\n\n" + lines +
        "\nПри выходе из HeatControl планировщик перестанет работать, "
        "а взведённые задания не будут выполнены.\n\nВыйти из программы?",
        "Прогрев печи", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) == wxYES;
}

// ============================================================
//  События от потоков
// ============================================================
void MainFrame::onDeviceState(wxThreadEvent& event) {
    DeviceState st = event.GetPayload<DeviceState>();
    // Активный ПИД-тест виден плитке и телеметрии: пока он идёт, состояние
    // показывается как «Тестирование», а не обычная «Работа».
    st.pid_test_no = PidTestRegistry::activeTestNo(st.id);
    st.pid_test_phase = static_cast<int>(PidTestRegistry::activePhase(st.id));
    if (dashboard_) {
        dashboard_->setDeviceState(st);
    }
    if (pidTest_) pidTest_->onState(st);

    // ---- Слежение за связью и снятие сигнала, когда причина ушла ----
    const auto secIt = recoverySec_.find(st.id);
    const int recoverySec = (secIt != recoverySec_.end()) ? secIt->second : 30;

    if (st.connected) {
        const bool wasOffline = offlineSince_.count(st.id) > 0;
        const wxDateTime offlineAt = wasOffline ? offlineSince_[st.id]
                                                : wxDateTime();
        offlineSince_.erase(st.id);

        // Журнал сразу: первая связь после запуска или восстановление после потери
        if (!everConnected_.count(st.id)) {
            everConnected_.insert(st.id);
            EventLog::write(EventType::DeviceLinkEstablished,
                "Связь установлена", st.id);
            // Панель сообщений не должна держать «потеряна связь» после
            // возврата: перезаписываем её тем же событием, что ушло в журнал
            SetStatusText(wxString::Format("Печь %d: связь установлена", st.id), 2);
        } else if (wasOffline) {
            long long outageSec = 0;
            if (offlineAt.IsValid()) {
                outageSec = (wxDateTime::Now() - offlineAt)
                                .GetSeconds().GetValue();
                if (outageSec < 0) outageSec = 0;
            }
            wxString details = wxString::Format(
                "Связь восстановлена (перерыв %lld с)", outageSec);
            auto errIt = lastLinkError_.find(st.id);
            if (errIt != lastLinkError_.end() && !errIt->second.empty())
                details += "; причина: " + errIt->second;
            EventLog::write(EventType::DeviceReconnected,
                details, st.id);
            SetStatusText(wxString::Format("Печь %d: связь восстановлена", st.id), 2);
            lastLinkError_.erase(st.id);
        }

        // Время ожидания кончилось само — полоску убираем
        if (dashboard_)
            dashboard_->setLinkRecovery(st.id, false, false, 0, wxDateTime());

        linkAlarmed_.erase(st.id);

        if (alarmPlaying_ && alarmIsError_ && alarmDeviceId_ == st.id) {
            if (alarmKind_ == AlarmKind::LinkLoss) {
                stopAlarm();
            } else if (alarmKind_ == AlarmKind::FurnaceAlarm && st.mode != 2) {
                // Прибор вышел из аварии
                stopAlarm();
            }
        }

        // Связь есть — «заглушка» оператора больше не нужна
        linkAlarmMuted_.erase(st.id);
    } else {
        if (offlineSince_.find(st.id) == offlineSince_.end()) {
            const wxDateTime now = wxDateTime::Now();
            offlineSince_[st.id] = now;

            // В журнал — сразу, не дожидаясь времени восстановления
            const bool hadLink = everConnected_.count(st.id) > 0;
            const wxString lostErr = wxString::FromUTF8(st.error);
            lastLinkError_[st.id] = lostErr;
            wxString details = hadLink ? wxString("Связь потеряна")
                                       : wxString("Связь не установлена при запуске");
            if (!lostErr.empty()) details += ": " + lostErr;
            EventLog::write(EventType::DeviceDisconnected, details, st.id);

            SetStatusText(wxString::Format("Печь %d: %s", st.id,
                hadLink ? "потеряна связь" : "нет связи"), 2);

            // Полоска восстановления на плитке
            if (dashboard_) {
                if (recoverySec > 0)
                    dashboard_->setLinkRecovery(st.id, true, false, recoverySec, now);
                else
                    dashboard_->setLinkRecovery(st.id, true, true, 0, now);
            }
        }
    }

    updateStatusBar();
}

// Раз в 2 секунды: если печь пропала надолго — поднять сигнал.
// Короткие провалы WiFi (меньше порога) сирену не включают.
void MainFrame::onLinkTick(wxTimerEvent&) {
    const wxDateTime now = wxDateTime::Now();
    std::vector<int> gone;

    for (const auto& it : offlineSince_) {
        const int id = it.first;

        // Сигналим только по печам, которые действительно опрашиваются
        if (std::find(enabledDeviceIds_.begin(), enabledDeviceIds_.end(), id) ==
            enabledDeviceIds_.end()) {
            gone.push_back(id);
            continue;
        }

        // Ждём столько, сколько задано для этой печи
        const auto secIt = recoverySec_.find(id);
        const int need = (secIt != recoverySec_.end()) ? secIt->second : 30;
        if ((now - it.second).GetSeconds() < need) continue;

        // Время вышло: полоска заливается красным, сигнал — один раз на потерю
        if (linkAlarmed_.count(id)) continue;
        linkAlarmed_.insert(id);
        if (dashboard_)
            dashboard_->setLinkRecovery(id, true, true, need, it.second);

        if (linkAlarmMuted_.count(id)) continue;   // оператор уже снял сигнал
        if (alarmPlaying_) continue;               // не перебиваем текущий сигнал

        startAlarm(AlarmKind::LinkLoss, id);
    }

    for (int id : gone) offlineSince_.erase(id);
}

void MainFrame::onPidTick(wxTimerEvent&) {
    if (!pidTest_) return;
    pidTest_->tick();
    // Штатное окончание ПИД-теста: звук «Завершено» (finish.wav) и плашка
    // с результатом; без рекомендации — error.wav и явная надпись.
    PidTestController::FinishNotice notice;
    while (pidTest_->takeFinishNotice(notice)) {
        if (notice.recommendation) {
            SetStatusText(wxString::Format(
                "Печь %d: ПИД-тест №%d завершён — рекомендация готова",
                notice.deviceId, notice.testNo), 2);
            startAlarm(AlarmKind::PidFinished, notice.deviceId);
        } else {
            SetStatusText(wxString::Format(
                "Печь %d: ПИД-тест №%d завершён без рекомендации",
                notice.deviceId, notice.testNo), 2);
            startAlarm(AlarmKind::PidFailed, notice.deviceId);
        }
    }
}

void MainFrame::onDeviceCommandResult(wxThreadEvent& event) {
    CommandResult res = event.GetPayload<CommandResult>();
    if (pidTest_ && pidTest_->onCommandResult(res)) return;
    if (warmup_ && warmup_->onCommandResult(res)) {
        syncWarmupUi();
        return;
    }

    if (!res.success) {
        // Читаемое имя команды для журнала и модального окна
        wxString commandName;
        switch (res.type) {
        case CommandType::LoadProgram: commandName = "загрузка программы";  break;
        case CommandType::Start:       commandName = "запуск программы";    break;
        case CommandType::Stop:        commandName = "остановка программы"; break;
        case CommandType::ReadConfig:  commandName = "чтение конфигурации"; break;
        default:                       commandName = "команда";             break;
        }

        EventLog::write(EventType::CommandError,
            wxString::Format("Устройство %d: %s",
                res.deviceId, wxString::FromUTF8(res.message)),
            res.deviceId);

        wxMessageBox(
            wxString::Format("Печь %d: %s не выполнена.\n\n%s",
                res.deviceId, commandName, wxString::FromUTF8(res.message)),
            "Ошибка команды", wxOK | wxICON_ERROR, this);
    } else {
        SetStatusText(wxString::Format("Печь %d: %s",
            res.deviceId, wxString::FromUTF8(res.message)), 2);

        // Команды из программы пишем в журнал только после успешного
        // подтверждения прибором. Иначе неудачный пуск оставался бы в
        // журнале как состоявшийся, а «Стоп» раньше писался как запуск.
        if (res.type == CommandType::Start) {
            EventLog::write(EventType::ProgramStarted,
                wxString::Format("Устройство %d, программа %d, с шага %d",
                                 res.deviceId, res.slot, res.startStep),
                res.deviceId);
        } else if (res.type == CommandType::Stop) {
            EventLog::write(EventType::ProgramStopped,
                wxString::Format("Устройство %d: остановка из программы",
                                 res.deviceId),
                res.deviceId);
        }
    }
}

void MainFrame::onExportRecipes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    PartRepository      repo(app->db());
    MaterialRepository  materials(app->db());
    ModeRepository      modes(app->db());
    CoolingRepository   cooling(app->db());
    DefaultRepository   defaults(app->db());
    CurveRepository     curves(app->db());
    ExclusionRepository exclusions(app->db());

    // Тот же список рецептов, но в режиме экспорта: фильтры работают,
    // а кнопки правки скрыты — выгружается то, что видно в списке
    PartDialog dlg(this, repo, materials, modes, cooling, defaults,
                   false, 0, 0, 0, 0.0, 0, 0, &curves, &exclusions,
                   nullptr, std::vector<Device>(), true);
    dlg.SetTitle("Экспорт рецептов");
    dlg.ShowModal();
}

void MainFrame::onImportRecipes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    RecipeImporter importer(app->db());
    ImportRecipesDialog dlg(this, importer);
    dlg.ShowModal();
}

void MainFrame::onExportSettings(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    const wxString defName = wxString::Format("Настройки_%s.zip",
        wxDateTime::Now().Format("%Y-%m-%d"));
    wxFileDialog dlg(this, "Экспорт настроек", wxEmptyString, defName,
                     "Архив настроек (*.zip)|*.zip",
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;

    wxString path = dlg.GetPath();
    if (!path.Lower().EndsWith(".zip")) path += ".zip";

    SettingsExporter exporter(app->db());
    SettingsExportReport rep;
    if (!exporter.run(path.utf8_string(), rep)) {
        wxMessageBox("Не удалось сохранить архив:\n" +
                         wxString::FromUTF8(exporter.lastError()),
                     "Экспорт настроек", wxOK | wxICON_ERROR, this);
        return;
    }

    wxMessageBox(wxString::Format(
        "Архив сохранён:\n%s\n\n"
        "Общих параметров: %d\n"
        "Интерфейсов связи: %d\n"
        "Печей: %d\n\n"
        "Пользователи не выгружаются.",
        path, rep.general, rep.connections, rep.devices),
        "Экспорт настроек", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ExportSettings,
        wxString::Format("Экспорт настроек: %s", path));
    Logger::info(wxString::Format(
        "Экспорт настроек: %s, общих %d, интерфейсов %d, печей %d",
        path, rep.general, rep.connections, rep.devices).ToStdString());
}

void MainFrame::onImportSettings(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsImporter importer(app->db());
    ImportSettingsDialog dlg(this, importer);
    if (dlg.ShowModal() == wxID_OK) {
        // Связь и печи могли измениться — перезапускаем опрос и обновляем плитки
        restartDevices();
    }
}

void MainFrame::onExportRoutes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    RouteRepository        repo(app->db());
    PartRepository         parts(app->db());
    MaterialRepository     materials(app->db());
    ModeRepository         modes(app->db());
    CoolingRepository      cooling(app->db());
    DefaultRepository      defaults(app->db());
    DefaultRouteRepository defaultRoutes(app->db());
    CurveRepository        curves(app->db());
    ExclusionRepository    exclusions(app->db());

    // Тот же список карт с фильтрами, но в режиме экспорта
    RouteDialog dlg(this, repo, parts, materials, modes, cooling, defaults, defaultRoutes,
                    nullptr, std::vector<Device>(), &curves, &exclusions, true);
    dlg.SetTitle("Экспорт технологических карт");
    dlg.ShowModal();
}

void MainFrame::onImportRoutes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    RouteImporter importer(app->db());
    ImportRoutesDialog dlg(this, importer);
    dlg.ShowModal();
}

void MainFrame::onExportTelemetry(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    ExportTelemetryDialog dlg(this, app->db());
    dlg.ShowModal();
}

void MainFrame::onExportReferences(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
    const wxString dataDir = exePath.GetPath() + wxFILE_SEP_PATH + "data";
    const wxString defName = wxString::Format("Справочники_%s.zip",
        wxDateTime::Now().Format("%Y-%m-%d"));

    wxFileDialog dlg(this, "Экспорт справочников", dataDir, defName,
                     "Архив ZIP (*.zip)|*.zip",
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;

    wxString path = dlg.GetPath();
    if (!path.Lower().EndsWith(".zip")) path += ".zip";

    ReferenceExporter exporter(app->db());
    RefExportReport rep;
    if (!exporter.run(path.utf8_string(), rep)) {
        wxMessageBox("Не удалось сохранить архив:\n" +
                         wxString::FromUTF8(exporter.lastError()),
                     "Экспорт справочников", wxOK | wxICON_ERROR, this);
        return;
    }

    const wxString msg = wxString::Format(
        "Архив сохранён:\n%s\n\n"
        "Материалов: %d\n"
        "Режимов: %d\n"
        "Сред: %d\n"
        "Шаблонов рецептов: %d\n"
        "Шагов шаблонов: %d\n"
        "Шаблонов тех. карт: %d\n"
        "Точек отпуска: %d\n"
        "Предупреждений: %d\n\n"
        "Скрытые записи не выгружались.",
        path,
        rep.materials.rows, rep.modes.rows, rep.cooling.rows,
        rep.templates.rows, rep.steps.rows, rep.cards.rows,
        rep.points.rows, rep.zones.rows);
    wxMessageBox(msg, "Экспорт справочников", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ExportDone,
        wxString::Format("Экспорт справочников: %s (%d записей)",
                         path, rep.totalRows()));
    Logger::info(wxString::Format(
        "Экспорт справочников: %s, записей %d",
        path, rep.totalRows()).ToStdString());
}

void MainFrame::onImportDefaults(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    // Импорт комплекта: восемь CSV из одной папки, одной транзакцией.
    // Старый однa-файловый импорт шаблонов оставлен в коде, но из меню
    // вызывается только комплект — иначе легко получить полу-загруженные
    // справочники и битые ссылки.
    ReferenceImporter importer(app->db());

    wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
    wxString seedFolder = exePath.GetPath() + wxFILE_SEP_PATH +
                          "data" + wxFILE_SEP_PATH +
                          "seed";

    ImportReferencesDialog dlg(this, importer, seedFolder);
    dlg.ShowModal();
}

void MainFrame::onHelpContents(wxCommandEvent&) {
    HelpManager::showHelp(this, "index");
}

void MainFrame::onHistory(wxCommandEvent&) {
    HelpManager::showHelp(this, "history");
}

void MainFrame::onTrayMenuOpen(wxCommandEvent&) {
    Show();
    Raise();
    Iconize(false);
    RequestUserAttention(wxUSER_ATTENTION_INFO);
}

void MainFrame::onTrayMenuExit(wxCommandEvent&) {
    reallyExit_ = true;
    Close(true);
}

void MainFrame::onDeviceProgramFinished(wxThreadEvent& event) {
    int deviceId = event.GetInt();

    EventLog::write(EventType::ProgramStopped,
        wxString::Format("Устройство %d: программа завершена", deviceId),
        deviceId);

    SetStatusText(wxString::Format("Печь %d: программа завершена", deviceId), 2);

    startAlarm(AlarmKind::Finished, deviceId);
}

// Пуск/остановка, которые оператор выполнил непосредственно на приборе.
// Пишет поток канала по смене режима; текущий пользователь программы к
// такой команде отношения не имеет, поэтому оператор в журнале пустой.
void MainFrame::onDeviceExternalCommand(wxThreadEvent& event) {
    const ExternalCommandInfo info =
        event.GetPayload<ExternalCommandInfo>();
    if (info.deviceId <= 0) return;

    wxString details;
    EventType eventType;
    if (info.type == CommandType::Start) {
        if (info.program >= 1 && info.program <= 3) {
            details = wxString::Format(
                "Устройство %d: запуск с панели прибора, программа %d",
                info.deviceId, info.program);
        } else {
            details = wxString::Format(
                "Устройство %d: запуск с панели прибора", info.deviceId);
        }
        eventType = EventType::ProgramStarted;
    } else if (info.type == CommandType::Stop) {
        details = wxString::Format(
            "Устройство %d: остановка с панели прибора", info.deviceId);
        eventType = EventType::ProgramStopped;
    } else {
        return;
    }

    EventLog::writeWithoutOperator(eventType, details, info.deviceId);
    Logger::info("Внешняя команда: " + details);
    SetStatusText(details, 2);
}

// ============================================================
//  Звуковая тревога
// ============================================================
void MainFrame::onDeviceError(wxThreadEvent& event) {
    int deviceId = event.GetInt();
    wxString reason = event.GetString();

    EventLog::write(EventType::CommandError,
        wxString::Format("Устройство %d: %s", deviceId, reason),
        deviceId);

    SetStatusText(wxString::Format("Печь %d: %s", deviceId, reason), 2);

    // Потеря связи — не повод сразу поднимать сирену: WiFi может моргнуть.
    // Сигнал включится, если связи не будет дольше порога (см. onLinkTick),
    // и снимется сам, когда связь вернётся (см. onDeviceState).
    if (reason == "Потеря связи с печью") return;

    startAlarm(AlarmKind::FurnaceAlarm, deviceId);
}

void MainFrame::startAlarm(AlarmKind kind, int deviceId) {
    if (kind == AlarmKind::None) return;

    const bool pidKind = (kind == AlarmKind::PidFinished || kind == AlarmKind::PidFailed);
    const bool isError = (kind != AlarmKind::Finished && kind != AlarmKind::PidFinished);

    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository sr(app->db());
    AppSettings cfg;
    if (!sr.load(cfg)) return;

    // Обычные сигналы при выключенном звуке не показываем; окончание
    // ПИД-теста показываем плашкой всегда, даже если звук отключён.
    if (!cfg.sound_enabled && !pidKind) return;

    // Запоминаем, что за событие (ошибка или завершение).
    // Ошибка приоритетнее: если уже играет завершение, а пришла ошибка —
    // переключаемся на ошибку.
    if (isError || !alarmPlaying_) {
        alarmIsError_ = isError;
        alarmKind_    = kind;
        alarmDeviceId_ = deviceId;
    }

    // Текст плашки
    wxString title;
    switch (alarmKind_) {
    case AlarmKind::LinkLoss:     title = "Нет связи";            break;
    case AlarmKind::FurnaceAlarm: title = "Ошибка";               break;
    case AlarmKind::Finished:     title = "Программа завершена";  break;
    case AlarmKind::PidFinished:  title = "ПИД-тест завершён — рекомендация готова"; break;
    case AlarmKind::PidFailed:    title = "ПИД-тест завершён без рекомендации";     break;
    default:                      title = "Сообщение";            break;
    }
    alarmText_->SetLabel(wxString::Format("%s: Печь %d", title, alarmDeviceId_));
    alarmPanel_->Show();
    Layout();

    // Проигрываем звук (если ещё не играет)
    if (!alarmPlaying_ && cfg.sound_enabled) {
        wxString soundFile = isError ? "error.wav" : "finish.wav";

        wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
        wxString soundPath = exePath.GetPath() + wxFILE_SEP_PATH +
                             "data" + wxFILE_SEP_PATH +
                             "sounds" + wxFILE_SEP_PATH + soundFile;

        if (wxFileName::FileExists(soundPath)) {
            wxSound sound(soundPath, false);
            if (sound.IsOk()) {
                sound.Play(wxSOUND_ASYNC | wxSOUND_LOOP);
                alarmPlaying_ = true;
            }
        } else {
            Logger::info("Sound file not found: " + soundPath.ToStdString());
        }

        // Таймер на автостоп
        if (cfg.sound_duration_sec > 0) {
            alarmTimer_->StartOnce(cfg.sound_duration_sec * 1000);
        }
    }

    // Принудительно показать главное окно поверх всех
    Show();
    Raise();
    Iconize(false);
    RequestUserAttention(wxUSER_ATTENTION_INFO);
}

void MainFrame::stopAlarm() {
    // Если оператор сам снял сигнал о потере связи — не поднимаем его снова,
    // пока печь не вернётся на связь (иначе при «мигающем» WiFi будет сирена).
    if (alarmKind_ == AlarmKind::LinkLoss && alarmDeviceId_ > 0)
        linkAlarmMuted_.insert(alarmDeviceId_);

    if (alarmPlaying_) {
        wxSound::Stop();
        alarmPlaying_ = false;
    }

    if (alarmTimer_->IsRunning()) {
        alarmTimer_->Stop();
    }

    alarmPanel_->Hide();
    Layout();
    alarmDevices_.Clear();
    alarmIsError_ = false;
    alarmKind_     = AlarmKind::None;
    alarmDeviceId_ = 0;
}

void MainFrame::updateAlarmPanel() {
    if (!alarmText_) return;

    wxString text;
    if (alarmKind_ == AlarmKind::PidFinished) {
        text = "ПИД-тест завершён — рекомендация готова: " + alarmDevices_;
    } else if (alarmKind_ == AlarmKind::PidFailed) {
        text = "ПИД-тест завершён без рекомендации: " + alarmDevices_;
    } else if (alarmIsError_) {
        text = "Ошибка: " + alarmDevices_;
    } else {
        text = "Программа завершена: " + alarmDevices_;
    }

    alarmText_->SetLabel(text);
    if (!alarmPanel_->IsShown()) {
        alarmPanel_->Show();
    }
    Layout();
}

void MainFrame::onStopAlarm(wxCommandEvent&) {
    stopAlarm();
}

void MainFrame::onRoutes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    RouteRepository        repo(app->db());
    PartRepository         parts(app->db());
    MaterialRepository     materials(app->db());
    ModeRepository         modes(app->db());
    CoolingRepository      cooling(app->db());
    DefaultRepository      defaults(app->db());
    DefaultRouteRepository defaultRoutes(app->db());
    CurveRepository        curves(app->db());
    ExclusionRepository    exclusions(app->db());

    // Печи для кнопок «Загрузить карту» (список и карточка карты):
    // включены в настройках и обслуживаются (галочка на плитке).
    std::vector<Device> furnaces;
    {
        DeviceRepository dr(app->db());
        std::vector<Device> all;
        if (dr.listAll(all)) {
            for (const auto& d : all)
                if (d.enable && d.service) furnaces.push_back(d);
        }
    }

    RouteDialog dlg(this, repo, parts, materials, modes, cooling, defaults, defaultRoutes,
                    &devices_, furnaces, &curves, &exclusions);
    dlg.ShowModal();
}
