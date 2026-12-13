#include "ui/MainFrame.h"
#include "ui/MaterialDialog.h"
#include "ui/ModeDialog.h"
#include "ui/CoolingDialog.h"
#include "ui/DefaultDialog.h"
#include "ui/PartDialog.h"
#include "ui/UserDialog.h"
#include "ui/SettingsDialog.h"
#include "ui/DeviceDialog.h"
#include "ui/LogDialog.h"
#include "ui/DashboardPanel.h"
#include "ui/PartDialog.h"
#include "ui/TelemetryDialog.h"
#include "ui/ImportReferencesDialog.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"
#include "data/PartRepository.h"
#include "data/UserRepository.h"
#include "data/SettingsRepository.h"
#include "data/DeviceRepository.h"
#include "data/TelemetryRepository.h"
#include "modbus/DeviceManager.h"
#include "modbus/DeviceThread.h"
#include "services/EventLog.h"
#include "services/ReferenceImporter.h"
#include "utils/Logger.h"
#include "utils/HelpManager.h"
#include "app/App.h"
#include "ui/AppIcon.xpm"
#include <wx/notifmsg.h>
#include <wx/display.h>
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/taskbar.h>
#include <wx/menu.h>
#include <wx/utils.h>   // для wxBell
#include "ui/RouteDialog.h"
#include "data/RouteRepository.h"
#include "data/DefaultRouteRepository.h"

MainFrame::MainFrame(const User& user, DeviceManager& devices)
    : wxFrame(nullptr, wxID_ANY, "HeatControl",
              wxDefaultPosition, wxSize(1200, 800))
    , user_(user)
    , devices_(devices)
{
    SetIcon(wxIcon(app_xpm));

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
        stopAlarm();
    }, alarmTimer_->GetId());

    Bind(wxEVT_BUTTON, &MainFrame::onStopAlarm, this, ID_StopAlarm);
    Bind(EVT_DEVICE_ERROR, &MainFrame::onDeviceError, this);

    SetTitle(wxString::Format("HeatControl — %s%s",
        wxString::FromUTF8(user_.name),
        user_.is_admin ? " (админ)" : ""));

    Bind(EVT_DEVICE_STATE,          &MainFrame::onDeviceState,          this);
    Bind(EVT_DEVICE_COMMAND_RESULT, &MainFrame::onDeviceCommandResult, this);
    Bind(EVT_DEVICE_PROGRAM_FINISHED, &MainFrame::onDeviceProgramFinished, this);
    Bind(wxEVT_CLOSE_WINDOW,        &MainFrame::onClose,                this);

    Bind(EVT_TILE_TELEMETRY_CLICKED, &MainFrame::onTileTelemetry, this);
    Bind(EVT_TILE_LOAD_CLICKED,      &MainFrame::onTileLoad,      this);
    Bind(EVT_TILE_START_CLICKED,     &MainFrame::onTileStart,     this);
    Bind(EVT_TILE_STOP_CLICKED,      &MainFrame::onTileStop,      this);

    // Применить сохранённую геометрию окна
    loadWindowGeometry();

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
    });
}

MainFrame::~MainFrame() {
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
    fileMenu->Append(wxID_EXIT, "Выход\tAlt+F4");
    mb->Append(fileMenu, "&Файл");

    wxMenu* dictMenu = new wxMenu();
    dictMenu->Append(ID_Materials, "Материалы");
    dictMenu->Append(ID_Modes,     "Режимы");
    dictMenu->Append(ID_Cooling,   "Среды охлаждения");
    dictMenu->Append(ID_Defaults,  "Значения по умолчанию");
    mb->Append(dictMenu, "&Справочники");

    wxMenu* partsMenu = new wxMenu();
    partsMenu->Append(ID_Parts,  "Список рецептов");
    partsMenu->Append(ID_Routes, "Карты маршрутов");
    mb->Append(partsMenu, "&Рецепты");

    wxMenu* logMenu = new wxMenu();
    logMenu->Append(ID_Log,       "События");
    mb->Append(logMenu, "&Журнал");

    wxMenu* usersMenu = new wxMenu();
    usersMenu->Append(ID_Users, "Пользователи");
    mb->Append(usersMenu, "П&ользователи");

    wxMenu* settingsMenu = new wxMenu();
    settingsMenu->Append(ID_Devices,        "Устройства");
    settingsMenu->Append(ID_Settings,       "Общие параметры");
    settingsMenu->AppendSeparator();
    settingsMenu->Append(ID_ImportDefaults, "Загрузка справочников...");
    mb->Append(settingsMenu, "&Настройки");

    wxMenu* helpMenu = new wxMenu();
    helpMenu->Append(ID_HelpContents, "Содержание справки\tF1");
    helpMenu->AppendSeparator();
    helpMenu->Append(wxID_ABOUT, "О программе");
    mb->Append(helpMenu, "Спр&авка");

    SetMenuBar(mb);

    Bind(wxEVT_MENU, &MainFrame::onExit,      this, wxID_EXIT);
    Bind(wxEVT_MENU, &MainFrame::onAbout,     this, wxID_ABOUT);
    Bind(wxEVT_MENU, &MainFrame::onMaterials, this, ID_Materials);
    Bind(wxEVT_MENU, &MainFrame::onModes,     this, ID_Modes);
    Bind(wxEVT_MENU, &MainFrame::onCooling,   this, ID_Cooling);
    Bind(wxEVT_MENU, &MainFrame::onDefaults,  this, ID_Defaults);
    Bind(wxEVT_MENU, &MainFrame::onParts,     this, ID_Parts);
    Bind(wxEVT_MENU, &MainFrame::onUsers,     this, ID_Users);
    Bind(wxEVT_MENU, &MainFrame::onSettings,  this, ID_Settings);
    Bind(wxEVT_MENU, &MainFrame::onDevices,   this, ID_Devices);
    Bind(wxEVT_MENU, &MainFrame::onImportDefaults, this, ID_ImportDefaults);
    Bind(wxEVT_MENU, &MainFrame::onHelpContents, this, ID_HelpContents);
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

    mb->Enable(ID_Materials, false);
    mb->Enable(ID_Modes,     false);
    mb->Enable(ID_Cooling,   false);
    mb->Enable(ID_Defaults,  false);
    mb->Enable(ID_Users,     false);
    mb->Enable(ID_Settings,  false);
    mb->Enable(ID_Devices,   false);
}

void MainFrame::updateStatusBar() {
    int n = devices_.connectedCount();
    SetStatusText(wxString::Format("Подключено: %d из 8", n), 0);
}

// ============================================================
//  Обновление состава плиток (только enable=1)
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

    std::vector<int> enabledIds;
    for (const auto& d : devs) {
        dashboard_->setDeviceName(d.id, wxString::FromUTF8(d.name));
        if (d.enable && !d.host.empty()) {
            enabledIds.push_back(d.id);
        }
    }
    dashboard_->refresh(enabledIds);
}

// ============================================================
//  Обработчики меню
// ============================================================
void MainFrame::onExit(wxCommandEvent&) {
    Close(true);
}

void MainFrame::onClose(wxCloseEvent& event) {
    Logger::info("MainFrame::onClose");

    if (alarmTimer_) alarmTimer_->Stop();
    if (alarmPlaying_) { wxSound::Stop(); alarmPlaying_ = false; }

    // Если нажали «Выход» в трее — закрываем по-настоящему
    if (reallyExit_) {
        saveWindowGeometry();
        devices_.stopAll();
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
        saveWindowGeometry();
        Hide();
        event.Veto();   // отменить закрытие

        // Первый раз — показать уведомление, чтобы пользователь знал
        static bool firstTime = true;
        if (firstTime) {
            firstTime = false;
            trayIcon_->ShowBalloon(
                "HeatControl",
                "Программа свёрнута в трей и продолжает работать.\n"
                "Двойной клик по иконке — открыть окно.",
                5000);
        }
    } else {
        // Обычное закрытие
        saveWindowGeometry();
        devices_.stopAll();
        event.Skip();
    }
}

void MainFrame::onAbout(wxCommandEvent&) {
    wxMessageBox(
        "HeatControl\n"
        "Система управления муфельными печами\n"
        "Версия 0.3\n\n"
        "2026",
        "О программе", wxOK | wxICON_INFORMATION, this);
}

void MainFrame::onStub(wxCommandEvent&) {
    wxMessageBox("В разработке", "HeatControl",
                 wxOK | wxICON_INFORMATION, this);
}

void MainFrame::onMaterials(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    MaterialRepository repo(app->db());
    MaterialDialog dlg(this, repo);
    dlg.ShowModal();
}

void MainFrame::onModes(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    ModeRepository repo(app->db());
    ModeDialog dlg(this, repo);
    dlg.ShowModal();
}

void MainFrame::onCooling(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    CoolingRepository repo(app->db());
    CoolingDialog dlg(this, repo);
    dlg.ShowModal();
}

void MainFrame::onDefaults(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;
    DefaultRepository  repo(app->db());
    MaterialRepository materials(app->db());
    ModeRepository     modes(app->db());
    CoolingRepository  cooling(app->db());
    DefaultDialog dlg(this, repo, materials, modes, cooling);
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

    // Включённые печи — для загрузки отдельного рецепта
    std::vector<Device> furnaces;
    {
        DeviceRepository dr(app->db());
        std::vector<Device> all;
        if (dr.listAll(all))
            for (const auto& d : all)
                if (d.enable && !d.host.empty()) furnaces.push_back(d);
    }

    PartDialog dlg(this, repo, materials, modes, cooling, defaults,
                   true, 0, 0, 0, 0.0, 0, &curves, &exclusions, &devices_, furnaces);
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
        wxString::Format("Печь %d, программа %d: '%s'",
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
    dlg.ShowModal();

    AppSettings cfg;
    if (repo.load(cfg)) {
        DeviceRepository dr(app->db());
        std::vector<Device> devs;
        if (dr.listAll(devs)) {
            for (const auto& d : devs) {
                if (d.enable && !d.host.empty())
                    devices_.restartDevice(d, cfg.poll_interval_sec);
            }
        }
    }
}

void MainFrame::onDevices(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    DeviceRepository repo(app->db());
    DeviceDialog dlg(this, repo);
    dlg.ShowModal();

    // Перечитать настройки и устройства
    SettingsRepository settingsRepo(app->db());
    AppSettings cfg;
    settingsRepo.load(cfg);

    std::vector<Device> devs;
    if (!repo.listAll(devs)) return;

    for (const auto& d : devs) {
        if (d.enable && !d.host.empty()) {
            devices_.restartDevice(d, cfg.poll_interval_sec);
        } else {
            devices_.stopDevice(d.id);
        }
    }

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

void MainFrame::onTileLoad(wxCommandEvent& event) {
    int id = event.GetInt();
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    DeviceState st = devices_.getState(id);

    // Читаем Device — чтобы получить last_part_id
    DeviceRepository dr(app->db());
    Device dev;
    bool haveDev = dr.getById(id, dev);

    PartRepository     repo(app->db());
    MaterialRepository materials(app->db());
    ModeRepository     modes(app->db());
    CoolingRepository  cooling(app->db());
    DefaultRepository  defaults(app->db());
    CurveRepository    curves(app->db());
    ExclusionRepository exclusions(app->db());

    // Печи для выбора; печь, с плитки которой открыли, ставим первой
    std::vector<Device> furnaces;
    {
        std::vector<Device> all;
        if (dr.listAll(all)) {
            for (const auto& d : all)
                if (d.id == id) { furnaces.push_back(d); break; }
            for (const auto& d : all)
                if (d.id != id && d.enable && !d.host.empty()) furnaces.push_back(d);
        }
    }

    PartDialog dlg(this, repo, materials, modes, cooling, defaults,
                   true, 0, 0, 0, 0.0, 0, &curves, &exclusions, &devices_, furnaces);
    if (dlg.ShowModal() != wxID_OK) return;

    // Если оператор выбрал другую печь — грузим в неё
    const int targetDevice = dlg.selectedDeviceId() > 0 ? dlg.selectedDeviceId() : id;

    DeviceCommand cmd;
    cmd.type  = CommandType::LoadProgram;
    cmd.slot  = dlg.selectedSlot();
    cmd.t_scl = 0;
    cmd.steps = dlg.selectedPart().steps;

    // Сохраняем «последний выбранный рецепт для этой печи»
    if (haveDev && targetDevice == id) {
        dev.last_part_id = dlg.selectedPart().id;
        dr.update(dev);
    }

    Logger::info(wxString::Format(
        "Отправка LoadProgram в печь %d: рецепт '%s', слот %d, шагов %d",
        targetDevice, wxString::FromUTF8(dlg.selectedPart().name),
        cmd.slot, static_cast<int>(cmd.steps.size())));

    devices_.sendCommand(targetDevice, cmd);
}

void MainFrame::onTileStart(wxCommandEvent& event) {
    int id = event.GetInt();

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
            wxString::Format("Запустить программу на печи %d?", id),
            "Подтверждение", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
        if (r != wxYES) return;
    }

    if (alarmPlaying_) {
        stopAlarm();
    }

    DeviceCommand cmd;
    cmd.type = CommandType::Start;
    devices_.sendCommand(id, cmd);

    EventLog::write(EventType::ProgramStarted,
        wxString::Format("Печь %d", id), id);

    Logger::info(wxString::Format("Отправлена команда Start в печь %d", id));
}

void MainFrame::onTileStop(wxCommandEvent& event) {
    int id = event.GetInt();

    int r = wxMessageBox(
        wxString::Format("Остановить программу на печи %d?", id),
        "Подтверждение", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (r != wxYES) return;

    DeviceCommand cmd;
    cmd.type = CommandType::Stop;
    devices_.sendCommand(id, cmd);
    EventLog::write(EventType::ProgramStarted,
        wxString::Format("Печь %d", id), id);
    Logger::info(wxString::Format("Отправлена команда Stop в печь %d", id));
}

// ============================================================
//  События от потоков
// ============================================================
void MainFrame::onDeviceState(wxThreadEvent& event) {
    DeviceState st = event.GetPayload<DeviceState>();
    if (dashboard_) {
        dashboard_->setDeviceState(st);
    }
    updateStatusBar();
}

void MainFrame::onDeviceCommandResult(wxThreadEvent& event) {
    CommandResult res = event.GetPayload<CommandResult>();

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
            wxString::Format("Печь %d: %s",
                res.deviceId, wxString::FromUTF8(res.message)),
            res.deviceId);

        wxMessageBox(
            wxString::Format("Печь %d: %s не выполнена.\n\n%s",
                res.deviceId, commandName, wxString::FromUTF8(res.message)),
            "Ошибка команды", wxOK | wxICON_ERROR, this);
    } else {
        SetStatusText(wxString::Format("Печь %d: %s",
            res.deviceId, wxString::FromUTF8(res.message)), 2);
    }
}

// ============================================================
//  Геометрия окна: сохранение и восстановление
// ============================================================
void MainFrame::loadWindowGeometry() {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository sr(app->db());
    AppSettings cfg;
    if (!sr.load(cfg)) return;

    if (cfg.window_width  > 200 && cfg.window_height > 200 &&
        cfg.window_width  < 5000 && cfg.window_height < 5000) {
        SetSize(cfg.window_width, cfg.window_height);
    }

    if (cfg.window_x >= 0 && cfg.window_y >= 0) {
        // Проверка: не уехало ли окно за пределы экрана
        // (например, если монитор отключили)
        wxRect win(cfg.window_x, cfg.window_y,
                   cfg.window_width, cfg.window_height);
        bool visible = false;
        for (unsigned int i = 0; i < wxDisplay::GetCount(); ++i) {
            wxRect screen = wxDisplay(i).GetClientArea();
            if (win.Intersects(screen)) { visible = true; break; }
        }
        if (visible) {
            SetPosition(wxPoint(cfg.window_x, cfg.window_y));
        } else {
            Centre();
        }
    } else {
        Centre();
    }
}

void MainFrame::saveWindowGeometry() {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository sr(app->db());
    AppSettings cfg;
    if (!sr.load(cfg)) return;

    wxRect r = GetRect();
    // Если окно развёрнуто — сохраняем «восстановленный» размер,
    // чтобы при следующем запуске оно не открывалось развёрнутым
    if (IsMaximized()) {
        r = GetScreenRect();   // fallback: размер экрана
    }

    cfg.window_x      = r.x;
    cfg.window_y      = r.y;
    cfg.window_width  = r.width;
    cfg.window_height = r.height;
    sr.save(cfg);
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
        wxString::Format("Печь %d: программа завершена", deviceId),
        deviceId);

    SetStatusText(wxString::Format("Печь %d: программа завершена", deviceId), 2);

    startAlarm(false, deviceId);   // false = завершение (не ошибка)
}

// ============================================================
//  Звуковая тревога
// ============================================================
void MainFrame::onDeviceError(wxThreadEvent& event) {
    int deviceId = event.GetInt();
    wxString reason = event.GetString();

    EventLog::write(EventType::CommandError,
        wxString::Format("Печь %d: %s", deviceId, reason),
        deviceId);

    SetStatusText(wxString::Format("Печь %d: %s", deviceId, reason), 2);

    startAlarm(true, deviceId);   // true = ошибка
}

void MainFrame::startAlarm(bool isError, int deviceId) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) return;

    SettingsRepository sr(app->db());
    AppSettings cfg;
    if (!sr.load(cfg)) return;

    if (!cfg.sound_enabled) return;

    // Запоминаем, что за событие (ошибка или завершение).
    // Ошибка приоритетнее: если уже играет завершение, а пришла ошибка —
    // переключаемся на ошибку.
    if (isError || !alarmPlaying_) {
        alarmIsError_ = isError;
    }

    // Обновляем текст плашки (имя печи — из текущего состояния)
    alarmText_->SetLabel(
        wxString::Format("%s: Печь %d",
            alarmIsError_ ? "Ошибка" : "Программа завершена",
            deviceId));
    alarmPanel_->Show();
    Layout();

    // Проигрываем звук (если ещё не играет)
    if (!alarmPlaying_) {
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
}

void MainFrame::updateAlarmPanel() {
    if (!alarmText_) return;

    wxString text;
    if (alarmIsError_) {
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

    // Включённые печи — для кнопки «Отправить в печь» внутри карты
    std::vector<Device> furnaces;
    {
        DeviceRepository dr(app->db());
        std::vector<Device> all;
        if (dr.listAll(all)) {
            for (const auto& d : all)
                if (d.enable && !d.host.empty()) furnaces.push_back(d);
        }
    }

    RouteDialog dlg(this, repo, parts, materials, modes, cooling, defaults, defaultRoutes,
                    &devices_, furnaces, &curves, &exclusions);
    dlg.ShowModal();
}