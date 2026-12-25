#include "ui/UpdateDialog.h"
#include "Version.h"
#include "BuildNumber.h"
#include "services/UpdateInstaller.h"
#include "utils/Logger.h"
#include "utils/HelpManager.h"

#include <wx/filename.h>
#include <wx/gauge.h>
#include <wx/timer.h>
#include <wx/tokenzr.h>

#include <algorithm>

namespace {

wxString sizeText(long long bytes) {
    return wxString::Format("%.1f МБ", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

wxString changesText(const std::vector<std::string>& changes) {
    wxString s;
    for (const auto& item : changes) {
        const wxString text = wxString::FromUTF8(item);
        if (text.Contains("\n")) {
            // Накопительная история: один элемент — блок версии
            // («Версия 0.4.27» и пункты через перевод строки).
            bool first = true;
            wxStringTokenizer lines(text, "\n");
            while (lines.HasMoreTokens()) {
                wxString line = lines.GetNextToken();
                line.Trim(true);
                line.Trim(false);
                if (line.IsEmpty()) continue;
                if (first) {
                    s += line + "\n";
                    first = false;
                } else {
                    if (line.StartsWith("- ") || line.StartsWith("— ") ||
                        line.StartsWith("• ") || line.StartsWith("· "))
                        line = line.Mid(2);
                    line.Trim(false);
                    s += "    • " + line + "\n";
                }
            }
            s += "\n";
        } else {
            // Совместимость со старым манифестом (простой список пунктов).
            s += wxString("• ") + text + "\n";
        }
    }
    return s;
}

} // namespace

UpdateDialog::UpdateDialog(wxWindow* parent, const std::string& publicUrl)
    : wxDialog(parent, wxID_ANY, "Обновление HeatControl",
               wxDefaultPosition, wxSize(620, 470),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , publicUrl_(publicUrl)
    , currentVersion_(heatcontrol::kAppVersion)
    , state_(State::Checking)
{
    buildUi();
    refreshUi();
    CentreOnParent();
    CallAfter([this]() { startCheck(); });
}

UpdateDialog::UpdateDialog(wxWindow* parent, const std::string& publicUrl,
                           const updates::CheckResult& found)
    : wxDialog(parent, wxID_ANY, "Обновление HeatControl",
               wxDefaultPosition, wxSize(620, 470),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , publicUrl_(publicUrl)
    , currentVersion_(found.currentVersion.empty() ? heatcontrol::kAppVersion
                                                   : found.currentVersion)
    , manifest_(found.latest)
    , state_(found.available && !found.latest.version.empty()
                 ? State::Available : State::UpToDate)
{
    buildUi();
    refreshUi();
    CentreOnParent();
}

UpdateDialog::~UpdateDialog() {
    if (timer_) {
        timer_->Stop();
        delete timer_;
        timer_ = nullptr;
    }
    cleanupStaged();
}

void UpdateDialog::buildUi() {
    SetMinSize(wxSize(560, 400));

    wxBoxSizer* root = new wxBoxSizer(wxVERTICAL);

    title_ = new wxStaticText(this, wxID_ANY, "");
    wxFont titleFont = title_->GetFont();
    titleFont.SetPointSize(titleFont.GetPointSize() + 3);
    titleFont.SetWeight(wxFONTWEIGHT_BOLD);
    title_->SetFont(titleFont);
    root->Add(title_, 0, wxLEFT | wxRIGHT | wxTOP, 14);

    details_ = new wxTextCtrl(this, wxID_ANY, "",
                              wxDefaultPosition, wxDefaultSize,
                              wxTE_MULTILINE | wxTE_READONLY);
    details_->SetMinSize(wxSize(-1, 190));
    root->Add(details_, 1, wxEXPAND | wxALL, 12);

    gauge_ = new wxGauge(this, wxID_ANY, 100);
    gauge_->SetMinSize(wxSize(-1, 18));
    gauge_->Hide();
    root->Add(gauge_, 0, wxEXPAND | wxLEFT | wxRIGHT, 14);

    progressLabel_ = new wxStaticText(this, wxID_ANY, "");
    progressLabel_->Hide();
    root->Add(progressLabel_, 0, wxLEFT | wxRIGHT | wxTOP, 14);

    wxBoxSizer* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    secondaryBtn_ = new wxButton(this, wxID_CANCEL, "Закрыть");
    primaryBtn_ = new wxButton(this, wxID_OK, "OK");
    buttons->Add(secondaryBtn_, 0, wxRIGHT, 8);
    buttons->Add(primaryBtn_, 0);
    root->Add(buttons, 0, wxEXPAND | wxALL, 14);

    SetSizer(root);

    Bind(wxEVT_BUTTON, &UpdateDialog::onPrimary, this, wxID_OK);
    Bind(wxEVT_BUTTON, &UpdateDialog::onSecondary, this, wxID_CANCEL);
    Bind(wxEVT_CLOSE_WINDOW, &UpdateDialog::onCloseWindow, this);
    Bind(wxEVT_CHAR_HOOK, &UpdateDialog::onCharHook, this);

    timer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, &UpdateDialog::onTimer, this, timer_->GetId());
}

void UpdateDialog::refreshUi() {
    if (timer_) timer_->Stop();
    gauge_->Hide();
    progressLabel_->Hide();
    primaryBtn_->Hide();
    secondaryBtn_->Enable(true);
    secondaryBtn_->SetLabel("Закрыть");
    primaryBtn_->SetLabel("OK");

    switch (state_) {
        case State::Checking:
            title_->SetLabel("Проверка обновлений");
            details_->SetValue(
                wxString("Проверяем публичную папку обновлений...\n\nАдрес:\n")
                + wxString::FromUTF8(publicUrl_));
            gauge_->Show();
            gauge_->SetRange(100);
            gauge_->Pulse();
            secondaryBtn_->SetLabel("Отмена");
            secondaryBtn_->Enable(!service_.IsCancelling());
            if (timer_) timer_->Start(100);
            break;

        case State::Available: {
            wxString newVersion = wxString::FromUTF8(manifest_.version);
            if (manifest_.build > 0)
                newVersion += wxString::Format(" (сборка %d)", manifest_.build);
            title_->SetLabel(wxString("Доступно обновление ") + newVersion);
            wxString text = wxString("Установлена версия: ") +
                            wxString::FromUTF8(currentVersion_) +
                            wxString::Format(" (сборка %d)", heatcontrol::kBuildNumber) + "\n" +
                            wxString("Новая версия: ") +
                            newVersion +
                            "\n\nИстория изменений (новые версии сверху):\n" +
                            changesText(manifest_.changes) +
                            "\nРазмер файла: " + sizeText(manifest_.size);
            if (manifest_.hasResources)
                text += "\nРесурсы (справка, звуки, стартовые справочники): " +
                        wxString::FromUTF8(manifest_.resources.file) +
                        " (" + sizeText(manifest_.resources.size) + ")";
            else if (manifest_.hasHelp)
                text += "\nСправка: " + wxString::FromUTF8(manifest_.help.file) +
                        " (" + sizeText(manifest_.help.size) + ")";
            details_->SetValue(text);
            primaryBtn_->SetLabel("Скачать и установить");
            primaryBtn_->Show();
            secondaryBtn_->SetLabel("Позже");
            break;
        }

        case State::Downloading: {
            title_->SetLabel(wxString("Загрузка обновления ") +
                             wxString::FromUTF8(manifest_.version));
            wxString downloadText;
            if (downloadingResources_)
                downloadText = wxString("Скачивание resources.zip (справка, звуки, "
                                        "стартовые справочники)...\n\n");
            else if (downloadingHelp_)
                downloadText = wxString("Скачивание help.zip (справка)...\n\n");
            else
                downloadText = wxString("Скачивание HeatControl.exe из публичной папки...\n\n");
            downloadText += wxString("Пожалуйста, подождите. Загрузку можно отменить.");
            details_->SetValue(downloadText);
            gauge_->Show();
            gauge_->SetRange(100);
            gauge_->SetValue(0);
            progressLabel_->Show();
            updateProgressLabel();
            secondaryBtn_->SetLabel("Отмена");
            secondaryBtn_->Enable(!service_.IsCancelling());
            if (timer_) timer_->Start(100);
            break;
        }

        case State::Confirming: {
            title_->SetLabel("Обновление готово к установке");
            wxString confirmText =
                wxString("Обновление ") +
                wxString::FromUTF8(manifest_.version) +
                wxString(" скачано и проверено (размер и SHA-256 совпадают).\n\n");
            if (manifest_.hasResources)
                confirmText += wxString("Архив ресурсов resources.zip тоже скачан, "
                                        "проверен и подготовлен.\n\n");
            else if (manifest_.hasHelp)
                confirmText += wxString("Справка help.zip тоже скачана, проверена "
                                        "и подготовлена.\n\n");
            confirmText += wxString("Установить сейчас?\n\n"
                                    "Программа будет закрыта, файл HeatControl.exe заменён,\n"
                                    "и новая версия запустится автоматически.\n");
            if (manifest_.hasResources)
                confirmText += wxString("Справка, звуки и стартовые справочники в data/ будут заменены новыми\n"
                                        "(старые — в data/*.old).\n"
                                        "База, настройки и пользовательские файлы не изменятся.\n");
            else if (manifest_.hasHelp)
                confirmText += wxString("Справка data/help будет заменена новой "
                                        "(старая — в data/help.old).\n"
                                        "База, настройки и остальные данные не изменятся.\n");
            else
                confirmText += wxString("Папка data/ и настройки не изменятся.\n");
            confirmText += wxString("Старый exe сохранится рядом как HeatControl.exe.old.");
            details_->SetValue(confirmText);
            primaryBtn_->SetLabel("Установить и перезапустить");
            primaryBtn_->Show();
            secondaryBtn_->SetLabel("Позже");
            break;
        }

        case State::Error:
            title_->SetLabel(retryKind_ == RetryKind::Check
                                 ? wxString("Не удалось проверить обновления")
                                 : wxString("Не удалось выполнить обновление"));
            details_->SetValue(wxString::FromUTF8(lastError_));
            if (retryKind_ != RetryKind::None) {
                primaryBtn_->SetLabel("Повторить");
                primaryBtn_->Show();
            }
            secondaryBtn_->SetLabel("Закрыть");
            break;

        case State::UpToDate:
            title_->SetLabel("Обновления не найдены");
            if (manifest_.version.empty()) {
                details_->SetValue(
                    wxString("На сервере пока нет описания доступных обновлений.\n\n") +
                    wxString("Установленная версия: ") +
                    wxString::FromUTF8(currentVersion_) + ".");
            } else {
                details_->SetValue(
                    wxString("Установлена последняя версия: ") +
                    wxString::FromUTF8(currentVersion_) +
                    wxString(".\n\nНа сервере: ") +
                    wxString::FromUTF8(manifest_.version) + ".");
            }
            secondaryBtn_->SetLabel("Закрыть");
            break;
    }

    Layout();
}

void UpdateDialog::startCheck() {
    state_ = State::Checking;
    closingAfterCancel_ = false;
    refreshUi();
    Logger::info(wxString("Обновления: ручная проверка ") +
                 wxString::FromUTF8(publicUrl_));
    if (!service_.CheckForUpdate(publicUrl_, currentVersion_, heatcontrol::kBuildNumber,
            [this](const updates::CheckResult& r) { onCheck(r); })) {
        showError(service_.lastError(), RetryKind::Check);
    }
}

void UpdateDialog::onCheck(const updates::CheckResult& result) {
    if (!result.ok) {
        if (closingAfterCancel_) {
            EndModal(wxID_CANCEL);
            return;
        }
        showError(result.error, RetryKind::Check);
        return;
    }
    closingAfterCancel_ = false;
    currentVersion_ = result.currentVersion.empty() ? currentVersion_
                                                    : result.currentVersion;
    manifest_ = result.latest;
    if (result.available && !manifest_.version.empty()) {
        state_ = State::Available;
        Logger::info(wxString("Обновления: доступна версия ") +
                     wxString::FromUTF8(manifest_.version));
    } else {
        state_ = State::UpToDate;
        Logger::info(wxString("Обновления: доступных обновлений нет (версия ") +
                     wxString::FromUTF8(currentVersion_) + ")");
    }
    refreshUi();
}

void UpdateDialog::startDownload() {
    if (manifest_.version.empty()) {
        showError("Не выбрано обновление для скачивания", RetryKind::None);
        return;
    }
    cleanupStaged();
    downloadingHelp_ = false;
    downloadingResources_ = false;
    helpDownloadFile_.clear();
    resourcesDownloadFile_.clear();
    downloadFile_ = updates::UpdateTempDir() + wxFILE_SEP_PATH +
                    wxString::FromUTF8(manifest_.version) + wxFILE_SEP_PATH +
                    wxString::FromUTF8(manifest_.exe);
    closingAfterCancel_ = false;
    state_ = State::Downloading;
    refreshUi();
    Logger::info(wxString("Обновления: скачивание ") +
                 wxString::FromUTF8(manifest_.version));
    if (!service_.Download(publicUrl_, manifest_, downloadFile_.utf8_string(),
            [this](bool ok, const std::string& path, const std::string& error) {
                onDownload(ok, path, error);
            })) {
        showError(service_.lastError(), RetryKind::Download);
    }
}

void UpdateDialog::onDownload(bool ok, const std::string& path,
                              const std::string& error) {
    if (!ok) {
        if (closingAfterCancel_) {
            Logger::info("Обновления: загрузка отменена пользователем");
            EndModal(wxID_CANCEL);
            return;
        }
        Logger::error(wxString("Обновления: ошибка загрузки: ") +
                      wxString::FromUTF8(error));
        showError(error, RetryKind::Download);
        return;
    }
    closingAfterCancel_ = false;

    const wxString downloaded = wxString::FromUTF8(path);
    if (downloadingResources_) {
        wxString stagedResources, stageError;
        if (!updates::StageResources(downloaded, updates::CurrentExePath(),
                                     manifest_, stagedResources, stageError)) {
            Logger::error("Обновления: ресурсы: " + stageError);
            wxRemoveFile(downloaded);
            downloadingResources_ = false;
            showError(stageError.utf8_string(), RetryKind::Download);
            return;
        }
        wxRemoveFile(downloaded);
        stagedResourcesDir_ = stagedResources;
        downloadingResources_ = false;
        state_ = State::Confirming;
        Logger::info(wxString("Обновления: ресурсы проверены и подготовлены ") +
                     stagedResources);
        refreshUi();
        return;
    }

    if (downloadingHelp_) {
        wxString stagedHelp, stageError;
        if (!updates::StageHelp(downloaded, updates::CurrentExePath(), manifest_,
                                stagedHelp, stageError)) {
            Logger::error("Обновления: справка: " + stageError);
            wxRemoveFile(downloaded);
            downloadingHelp_ = false;
            showError(stageError.utf8_string(), RetryKind::Download);
            return;
        }
        wxRemoveFile(downloaded);
        stagedHelpDir_ = stagedHelp;
        downloadingHelp_ = false;
        state_ = State::Confirming;
        Logger::info(wxString("Обновления: справка проверена и подготовлена ") +
                     stagedHelp);
        refreshUi();
        return;
    }

    wxString staged, stageError;
    if (!updates::StageUpdate(downloaded, updates::CurrentExePath(), manifest_,
                              staged, stageError)) {
        Logger::error("Обновления: " + stageError);
        wxRemoveFile(downloaded);
        showError(stageError.utf8_string(), RetryKind::Download);
        return;
    }
    wxRemoveFile(downloaded);
    stagedExe_ = staged;
    if (manifest_.hasResources) {
        resourcesDownloadFile_ = updates::UpdateTempDir() + wxFILE_SEP_PATH +
                                 wxString::FromUTF8(manifest_.version) + wxFILE_SEP_PATH +
                                 wxString::FromUTF8(manifest_.resources.file);
        downloadingResources_ = true;
        state_ = State::Downloading;
        refreshUi();
        Logger::info("Обновления: скачивание resources.zip");
        if (!service_.DownloadResources(publicUrl_, manifest_,
                resourcesDownloadFile_.utf8_string(),
                [this](bool ok, const std::string& path, const std::string& error) {
                    onDownload(ok, path, error);
                })) {
            downloadingResources_ = false;
            showError(service_.lastError(), RetryKind::Download);
        }
        return;
    }
    if (manifest_.hasHelp) {
        helpDownloadFile_ = updates::UpdateTempDir() + wxFILE_SEP_PATH +
                            wxString::FromUTF8(manifest_.version) + wxFILE_SEP_PATH +
                            wxString::FromUTF8(manifest_.help.file);
        downloadingHelp_ = true;
        state_ = State::Downloading;
        refreshUi();
        Logger::info("Обновления: скачивание help.zip");
        if (!service_.DownloadHelp(publicUrl_, manifest_,
                helpDownloadFile_.utf8_string(),
                [this](bool ok, const std::string& path, const std::string& error) {
                    onDownload(ok, path, error);
                })) {
            downloadingHelp_ = false;
            showError(service_.lastError(), RetryKind::Download);
        }
        return;
    }
    state_ = State::Confirming;
    Logger::info(wxString("Обновления: файл проверен и подготовлен ") + staged);
    refreshUi();
}

void UpdateDialog::showError(const std::string& utf8Error, RetryKind retry) {
    lastError_ = utf8Error;
    retryKind_ = retry;
    state_ = State::Error;
    refreshUi();
}

void UpdateDialog::onPrimary(wxCommandEvent&) {
    switch (state_) {
        case State::Available:
            startDownload();
            break;
        case State::Confirming:
            approved_ = manifest_;
            installRequested_ = true;
            EndModal(wxID_OK);
            break;
        case State::Error:
            if (retryKind_ == RetryKind::Check) startCheck();
            else if (retryKind_ == RetryKind::Download) startDownload();
            break;
        default:
            break;
    }
}

void UpdateDialog::onSecondary(wxCommandEvent&) {
    if (state_ == State::Checking || state_ == State::Downloading) {
        cancelActive();
        return;
    }
    requestClose();
}

void UpdateDialog::cancelActive() {
    if (!service_.IsBusy()) return;
    closingAfterCancel_ = true;
    secondaryBtn_->Enable(false);
    secondaryBtn_->SetLabel("Отмена...");
    service_.Cancel();
}

void UpdateDialog::requestClose() {
    if (service_.IsBusy()) {
        cancelActive();
        return;
    }
    cleanupStaged();
    if (IsModal()) EndModal(wxID_CANCEL);
    else Destroy();
}

void UpdateDialog::cleanupStaged() {
    if (installRequested_) return;
    if (!stagedExe_.empty() && wxFileExists(stagedExe_)) wxRemoveFile(stagedExe_);
    stagedExe_.clear();
    if (!stagedHelpDir_.empty()) {
        if (wxFileName::DirExists(stagedHelpDir_))
            wxFileName::Rmdir(stagedHelpDir_, wxPATH_RMDIR_RECURSIVE);
        stagedHelpDir_.clear();
    }
    if (!stagedResourcesDir_.empty()) {
        if (wxFileName::DirExists(stagedResourcesDir_))
            wxFileName::Rmdir(stagedResourcesDir_, wxPATH_RMDIR_RECURSIVE);
        stagedResourcesDir_.clear();
    }
}

void UpdateDialog::updateProgressLabel() {
    const long long received = service_.BytesReceived();
    const long long expected = service_.BytesExpected();
    if (expected > 0) {
        int percent = static_cast<int>((received * 100) / expected);
        if (percent < 0) percent = 0;
        if (percent > 100) percent = 100;
        gauge_->SetValue(percent);
        progressLabel_->SetLabel(wxString::Format("Скачано %d%% (%s из %s)",
                                                  percent,
                                                  sizeText(received),
                                                  sizeText(expected)));
    } else {
        gauge_->Pulse();
        progressLabel_->SetLabel(wxString("Скачано ") + sizeText(received));
    }
}

void UpdateDialog::onTimer(wxTimerEvent&) {
    if (state_ == State::Checking) {
        gauge_->Pulse();
    } else if (state_ == State::Downloading) {
        updateProgressLabel();
    }
}

void UpdateDialog::onCloseWindow(wxCloseEvent& event) {
    if (service_.IsBusy()) {
        if (!service_.IsCancelling()) {
            closingAfterCancel_ = true;
            service_.Cancel();
        }
        if (event.CanVeto()) event.Veto();
        return;
    }
    cleanupStaged();
    if (event.CanVeto()) {
        event.Veto();
        if (IsModal()) EndModal(wxID_CANCEL);
        else Destroy();
    } else {
        event.Skip();
    }
}

void UpdateDialog::onCharHook(wxKeyEvent& event) {
    if (event.GetKeyCode() == WXK_F1) {
        HelpManager::showHelp(this, "updates");
        return;
    }
    if (event.GetKeyCode() == WXK_ESCAPE) {
        if (state_ == State::Checking || state_ == State::Downloading)
            cancelActive();
        else
            requestClose();
        return;
    }
    event.Skip();
}

void UpdateDialog::ShowWhatsNew(wxWindow* parent,
                                const std::string& version,
                                const std::vector<std::string>& changes) {
    wxDialog dlg(parent, wxID_ANY,
                 wxString("История изменений — HeatControl ") + wxString::FromUTF8(version),
                 wxDefaultPosition, wxSize(600, 420),
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    dlg.SetMinSize(wxSize(480, 300));

    wxBoxSizer* root = new wxBoxSizer(wxVERTICAL);
    wxStaticText* title = new wxStaticText(&dlg, wxID_ANY,
        wxString("HeatControl обновлён до версии ") + wxString::FromUTF8(version));
    wxFont font = title->GetFont();
    font.SetPointSize(font.GetPointSize() + 2);
    font.SetWeight(wxFONTWEIGHT_BOLD);
    title->SetFont(font);
    root->Add(title, 0, wxLEFT | wxRIGHT | wxTOP, 14);

    wxTextCtrl* text = new wxTextCtrl(&dlg, wxID_ANY, "",
        wxDefaultPosition, wxDefaultSize,
        wxTE_MULTILINE | wxTE_READONLY);
    text->SetValue(wxString("История изменений (новые версии сверху):\n") +
                   changesText(changes));
    root->Add(text, 1, wxEXPAND | wxALL, 12);

    wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
    row->AddStretchSpacer();
    wxButton* closeBtn = new wxButton(&dlg, wxID_OK, "Закрыть");
    closeBtn->SetDefault();
    row->Add(closeBtn, 0);
    root->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 14);

    dlg.SetSizer(root);
    dlg.CentreOnParent();
    HelpManager::bindF1(&dlg, "updates");
    dlg.ShowModal();
}
