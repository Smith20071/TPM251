#include "app/App.h"
#include "Version.h"
#include "BuildNumber.h"
#include "ui/MainFrame.h"
#include "ui/LoginDialog.h"
#include "ui/FirstRunDialog.h"
#include "ui/SeedCardsDialog.h"
#include "data/SettingsRepository.h"
#include "data/DeviceRepository.h"
#include "data/ConnectionRepository.h"
#include "services/EventLog.h"
#include "services/SeedData.h"
#include "services/TelemetryLog.h"
#include "services/UpdateInstaller.h"
#include "utils/Logger.h"
#include "utils/WindowState.h"
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/strconv.h>

bool App::OnInit() {
    // Узкие строковые литералы собираются в CP1251 (-fexec-charset=CP1251).
    // wxWidgets по умолчанию декодирует char* через системную ANSI-кодировку
    // (wxConvLibc), поэтому на нерусской Windows меню и сообщения становятся
    // «Ôàéë». Принудительно используем CP1251 на всех машинах.
    static wxCSConv cp1251Conv(wxFONTENCODING_CP1251);
    wxMBConv* oldLibc = wxConvLibcPtr;
    wxConvLibcPtr = &cp1251Conv;
    if (wxConvCurrent == oldLibc || wxConvCurrent == nullptr)
        wxConvCurrent = &cp1251Conv;

    // Режим помощника обновления: никакой БД, логов и окон входа.
    if (updates::IsUpdaterHelperMode()) {
        helperMode_ = true;
        return true;
    }

    // Проверка единственного экземпляра
    instanceChecker_ = std::make_unique<wxSingleInstanceChecker>("HeatControl");

    if (instanceChecker_->IsAnotherRunning()) {
        wxMessageBox(
            "HeatControl уже запущен.\n\n"
            "Если окно не видно, проверьте иконку в системном трее "
            "(возле часов).",
            "HeatControl", wxOK | wxICON_INFORMATION);
        return false;
    }

    // Почистим временные файлы прошлого обновления (если helper уже завершился).
    updates::CleanupUpdateTemp();

    // Путь к БД
    wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
    wxString dataDir = exePath.GetPath() + wxFILE_SEP_PATH + "data";
    if (!wxFileName::DirExists(dataDir))
        wxFileName::Mkdir(dataDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxString dbPath  = dataDir + wxFILE_SEP_PATH + "heatcontrol.db";
    wxString logPath = dataDir + wxFILE_SEP_PATH + "heatcontrol.log";
    const wxString seedDir = dataDir + wxFILE_SEP_PATH + "seed";
    const bool dbExisted = wxFileName::FileExists(dbPath);

    Logger::init(logPath.ToStdString());
    Logger::info("=== Запуск приложения ===");
    Logger::info(wxString("Версия программы: ") + wxString::FromAscii(heatcontrol::kAppVersion));
    Logger::info("Путь к БД: " + dbPath.ToStdString());

    // Открытие БД с проверкой целостности и восстановлением после аварии
    db_ = std::make_unique<Database>();
    std::string dbReport;
    const int dbState = db_->openChecked(dbPath.ToStdString(), dbReport);

    if (dbState < 0) {
        Logger::error("Не удалось открыть БД: " + db_->lastError());
        wxMessageBox(wxString::Format("Не удалось открыть БД:\n%s\n\nОшибка: %s",
                        dbPath, db_->lastError()),
                     "Ошибка", wxOK | wxICON_ERROR);
        return false;
    }
    Logger::info("БД открыта");

    // Новая база: и стартовые справочники, и окно README показываем один раз.
    const bool newDatabase = !dbExisted || dbState == 2;

    if (dbState > 0) {
        Logger::info("База восстановлена: " + dbReport);
        wxMessageBox(
            wxString(dbState == 1
                        ? "Проверка базы данных нашла повреждения, они устранены.\n\n"
                        : "База данных была повреждена, восстановить её не удалось.\n"
                          "Создана новая база, старая сохранена рядом.\n\n")
            + wxString(dbReport.c_str()),
            "База данных", wxOK | wxICON_WARNING);
    }

    if (!db_->initSchema()) {
        Logger::error("Не удалось создать схему: " + db_->lastError());
        wxMessageBox(wxString::Format("Не удалось создать схему:\n%s",
                        db_->lastError()),
                     "Ошибка", wxOK | wxICON_ERROR);
        return false;
    }
    Logger::info("Схема инициализирована");

    // Геометрия окон: размеры и положение хранятся в базе
    WindowState::init(db_.get());

    EventLog::init(db_.get());
    TelemetryLog::init(db_.get());
    EventLog::writeWithoutOperator(EventType::AppStarted,
        wxString::Format("HeatControl %s, сборка %d",
            wxString::FromAscii(heatcontrol::kAppVersion),
            heatcontrol::kBuildNumber));

    // Первый запуск: в только что созданную базу автоматически загружаем
    // стартовые справочники из data/seed, чтобы пользователь сразу видел
    // заполненные разделы. Существующие базы никогда не перезаписываются.
    if (newDatabase) {
        if (!wxFileName::DirExists(seedDir)) {
            Logger::info("Стартовые справочники: папка data/seed не найдена");
        } else {
            wxString summary, seedError;
            if (seeddata::importStarterSet(*db_, seedDir, summary, seedError)) {
                Logger::info("Стартовые справочники загружены: " + summary);
                if (!seeddata::markSeedCardsApplied(dataDir, seedDir))
                    Logger::error("Не удалось сохранить отметку о загруженном cards.csv");
            } else {
                Logger::error("Стартовые справочники: " + seedError);
                wxMessageBox(
                    "Не удалось автоматически загрузить стартовые справочники:\n" +
                        seedError +
                        "\n\nИх можно загрузить вручную: "
                        "«Настройки» - «Загрузка справочников...».",
                    "Первый запуск", wxOK | wxICON_WARNING);
            }
        }
    }

    // Настройки
    SettingsRepository settings(*db_);
    AppSettings cfg;
    if (!settings.load(cfg)) {
        Logger::error("Не удалось загрузить настройки: " + settings.lastError());
        wxMessageBox("Не удалось загрузить настройки:\n"
                     + wxString::FromUTF8(settings.lastError())
                     + "\n\nБудут использованы значения по умолчанию.",
                     "Настройки", wxOK | wxICON_WARNING);
    } else {
        Logger::info("Настройки загружены (poll=" + std::to_string(cfg.poll_interval_sec) +
                     " с, попыток чтения=" + std::to_string(cfg.read_attempts) + ")");
        // ID установки: один раз для новой базы или базы, обновлённой со старой версии.
        // Если ID уже есть — не меняем его никогда.
        if (cfg.installation_id.empty()) {
            const std::string id = settings.ensureInstallationId();
            if (!id.empty()) {
                cfg.installation_id = id;
                Logger::info("Создан ID установки: " + id);
            } else {
                Logger::error("Не удалось создать ID установки: " + settings.lastError());
            }
        }
    }

    // Первый запуск: показываем README из папки программы, чтобы логин и
    // пароль администратора (admin/admin) были перед глазами, а не только
    // в текстовом файле рядом с exe.
    if (newDatabase) {
        const wxString readmePath = exePath.GetPath() + wxFILE_SEP_PATH + "READ_ME.txt";
        const wxString readmeText = FirstRunDialog::loadReadme(readmePath);
        if (readmeText.empty()) {
            Logger::info("Памятка первого запуска: READ_ME.txt не найдена или пуста, "
                         "показана встроенная подсказка");
        } else {
            Logger::info("Памятка первого запуска: показан READ_ME.txt");
        }
        FirstRunDialog readmeDlg(nullptr, readmeText);
        readmeDlg.ShowModal();
    }

    // Вход
    Logger::info("Показ окна входа...");
    wxString loginName = wxString::FromUTF8(cfg.last_user_name);
    if (loginName.empty()) loginName = "admin";
    LoginDialog dlg(nullptr, loginName);
    if (dlg.ShowModal() != wxID_OK) {
        Logger::info("Вход отменён пользователем");
        EventLog::write(EventType::LoginCancelled, "Окно входа закрыто без авторизации");
        return false;
    }

    Logger::info("Вход выполнен: " + dlg.user().name);
    EventLog::setUser(dlg.user());
    EventLog::write(EventType::Login, "Пользователь: " + dlg.user().name);

    cfg.last_user_name = dlg.user().name;
    settings.save(cfg);

    // Если data/seed пришёл с обновлением программы, у администратора можно
    // спросить, какие текстовые поля существующих шаблонов тех. карт заменить.
    // Остальные справочники и пользовательские данные не трогаем.
    if (dlg.user().is_admin && dbExisted && dbState != 2) {
        seeddata::TemplateUpdateOffer offer;
        wxString offerError;
        if (!seeddata::checkTemplateUpdate(*db_, dataDir, seedDir, offer, offerError)) {
            Logger::error("Проверка обновления шаблонов тех. карт: " + offerError);
        } else if (offer.available) {
            SeedCardsDialog seedDlg(nullptr, offer.stats);
            const bool apply = seedDlg.ShowModal() == wxID_OK;
            if (apply) {
                const bool updateNotes = seedDlg.UpdateNotes();
                const bool updatePurpose = seedDlg.UpdatePurpose();
                seeddata::TemplateTextUpdateReport rep;
                wxString updateError;
                if (seeddata::updateTemplateTexts(*db_, offer.cards,
                                                  updateNotes, updatePurpose,
                                                  rep, updateError)) {
                    Logger::info(wxString::Format(
                        "Шаблоны тех. карт: обновлено примечаний %d, назначений %d",
                        rep.updatedNotes, rep.updatedPurpose));
                    EventLog::write(EventType::ImportDone, wxString::Format(
                        "Обновлены поля шаблонов тех. карт: «Примечание» — %d, "
                        "«Назначение» — %d", rep.updatedNotes, rep.updatedPurpose));
                    wxMessageBox(wxString::Format(
                        "Шаблоны тех. карт обновлены.\n"
                        "«Примечание»: %d\n«Назначение»: %d",
                        rep.updatedNotes, rep.updatedPurpose),
                        "Шаблоны тех. карт", wxOK | wxICON_INFORMATION);
                } else {
                    Logger::error("Обновление шаблонов тех. карт: " + updateError);
                    wxMessageBox("Не удалось обновить шаблоны тех. карт:\n" +
                                     updateError,
                                 "Шаблоны тех. карт", wxOK | wxICON_ERROR);
                }
            }
            // Предложение показываем один раз для каждого нового cards.csv;
            // при отказе его всегда можно загрузить вручную.
            seeddata::saveCardsFingerprint(dataDir, offer.fingerprint);
        }
    }

    // Менеджер устройств
    Logger::info("Создание DeviceManager...");
    devices_ = std::make_unique<DeviceManager>();

    // Главное окно
    Logger::info("Создание MainFrame...");
    MainFrame* frame = new MainFrame(dlg.user(), *devices_);
    Logger::info("MainFrame создан");

    SetTopWindow(frame);
    devices_->setSink(frame);
    Logger::info("Sink установлен");

    // Запуск потоков: один поток на канал связи (COM-порт или TCP-шлюз)
    {
        ConnectionRepository connRepo(*db_);
        DeviceRepository     deviceRepo(*db_);

        std::vector<Connection> conns;
        std::vector<Device>     devs;

        if (!connRepo.listAll(conns))
            Logger::error("Не удалось прочитать интерфейсы: " + connRepo.lastError());
        if (!deviceRepo.listAll(devs))
            Logger::error("Не удалось прочитать устройства: " + deviceRepo.lastError());

        devices_->configure(conns, devs, cfg.poll_interval_sec, cfg.read_attempts);

        int enabledChannels = 0;
        for (const auto& c : conns) {
            if (!c.enable) continue;
            int own = 0;
            for (const auto& d : devs)
                if (d.enable && d.connection_id == c.id) ++own;
            if (own == 0) continue;
            ++enabledChannels;
            Logger::info(wxString::Format(
                "Канал %d '%s' (%s): печей %d",
                c.id, wxString::FromUTF8(c.name),
                c.kind == 1 ? "RTU" : "TCP", own));
        }
        Logger::info("Запущено потоков-каналов: " + std::to_string(enabledChannels));
    }

    Logger::info("Показ MainFrame...");
    frame->Show(true);
    Logger::info("MainFrame показан, OnInit завершён");
    return true;
}

int App::OnRun() {
    if (helperMode_) return updates::RunUpdaterHelper();
    return wxApp::OnRun();
}

int App::OnExit() {
    if (helperMode_) return 0;
    Logger::info("=== OnExit ===");

    if (devices_) {
        Logger::info("Остановка потоков устройств...");
        devices_->stopAll();
        Logger::info("Потоки остановлены");
    }

    EventLog::write(EventType::Logout, "Приложение завершено");

    devices_.reset();
    db_.reset();
    Logger::info("=== Приложение завершено ===");
    Logger::close();
    return 0;
}
