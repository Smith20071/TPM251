#pragma once

#include <wx/wx.h>

#include <string>
#include <vector>

#include "services/UpdateService.h"

class wxGauge;
class wxTimer;

// Диалог проверки/скачивания/установки обновления.
// Для ручной проверки создаётся без результата — проверка стартует сама.
// Для уже найденного обновления (тихая автопроверка) передаётся результат.
class UpdateDialog : public wxDialog {
public:
    UpdateDialog(wxWindow* parent, const std::vector<updates::UpdateSource>& sources);
    UpdateDialog(wxWindow* parent, const std::vector<updates::UpdateSource>& sources,
                 const updates::CheckResult& found);
    ~UpdateDialog() override;

    bool InstallRequested() const { return installRequested_; }
    bool CheckSucceeded() const { return lastCheckOk_; }
    const updates::Manifest& ApprovedManifest() const { return approved_; }
    const wxString& StagedExe() const { return stagedExe_; }
    const wxString& StagedHelpDir() const { return stagedHelpDir_; }
    const wxString& StagedResourcesDir() const { return stagedResourcesDir_; }

    // Окно «Что нового» после первого запуска новой версии.
    static void ShowWhatsNew(wxWindow* parent,
                             const std::string& version,
                             const std::vector<std::string>& changes);

private:
    enum class State { Checking, Available, Downloading, Confirming, Error, UpToDate };
    enum class RetryKind { None, Check, Download };

    void buildUi();
    void refreshUi();
    void startCheck();
    void startDownload();
    void onCheck(const updates::CheckResult& result);
    void onDownload(bool ok, const std::string& path, const std::string& error);
    void showError(const std::string& utf8Error, RetryKind retry);

    void onPrimary(wxCommandEvent&);
    void onSecondary(wxCommandEvent&);
    void onTimer(wxTimerEvent&);
    void onCloseWindow(wxCloseEvent&);
    void onCharHook(wxKeyEvent&);

    void requestClose();
    void cancelActive();
    void cleanupStaged();
    void updateProgressLabel();

    std::vector<updates::UpdateSource> sources_;
    updates::UpdateSource selectedSource_;
    std::string currentVersion_;
    updates::Manifest manifest_;
    updates::Manifest approved_;
    updates::UpdateService service_;

    State state_ = State::Checking;
    RetryKind retryKind_ = RetryKind::None;
    std::string lastError_;
    wxString stagedExe_;
    wxString stagedHelpDir_;
    wxString stagedResourcesDir_;
    wxString downloadFile_;
    bool installRequested_ = false;
    bool lastCheckOk_ = false;
    bool closingAfterCancel_ = false;

    wxStaticText* title_ = nullptr;
    wxTextCtrl*   details_ = nullptr;
    wxGauge*      gauge_ = nullptr;
    wxStaticText* progressLabel_ = nullptr;
    wxButton*     primaryBtn_ = nullptr;
    wxButton*     secondaryBtn_ = nullptr;
    wxTimer*      timer_ = nullptr;
};
