#include "services/UpdateService.h"
#include <wx/file.h>
#include <wx/filename.h>
#include "Version.h"

#include <wx/app.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/string.h>
#include <wx/utils.h>

#include <algorithm>
#include <utility>

namespace updates {

namespace {

std::string U8(const char* s) { return wxString(s).utf8_string(); }

std::string httpError(int status) {
    return wxString::Format("Сервер вернул HTTP %d", status).utf8_string();
}

bool readResponseBody(const wxWebResponse& response,
                      std::string& out,
                      std::string& error,
                      size_t limit) {
    out.clear();
    error.clear();
    wxInputStream* in = response.IsOk() ? response.GetStream() : nullptr;
    if (!in) {
        error = U8("Не удалось прочитать ответ сервера");
        return false;
    }
    char buf[16384];
    for (;;) {
        in->Read(buf, sizeof(buf));
        const size_t n = in->LastRead();
        if (n == 0) break;
        if (out.size() + n > limit) {
            error = U8("Слишком большой ответ сервера");
            return false;
        }
        out.append(buf, n);
    }
    return true;
}

bool replaceDownloadedFile(const wxString& source, const wxString& dest) {
    if (!wxFileExists(source)) return false;
    if (wxFileExists(dest)) {
        if (!wxRemoveFile(dest)) return false;
    }
    if (wxRenameFile(source, dest, true)) return true;
    if (wxCopyFile(source, dest, true)) {
        wxRemoveFile(source);
        return true;
    }
    return false;
}

} // namespace

UpdateService::UpdateService() {
    Bind(wxEVT_WEBREQUEST_STATE, &UpdateService::onWebState, this);
}

UpdateService::~UpdateService() {
    // Не оставляем живой запрос с указателем на разрушенный обработчик.
    checkCallback_ = nullptr;
    downloadCallback_ = nullptr;
    if (phase_ != Phase::Idle) {
        if (request_.IsOk()) {
            cancelling_ = true;
            request_.Cancel();
            while (request_.IsOk())
                wxYield();
        } else {
            request_ = wxWebRequest();
            phase_ = Phase::Idle;
        }
    }
}

long long UpdateService::BytesReceived() const {
    return request_.IsOk() ? static_cast<long long>(request_.GetBytesReceived()) : 0;
}

long long UpdateService::BytesExpected() const {
    return request_.IsOk() ? static_cast<long long>(request_.GetBytesExpectedToReceive()) : 0;
}

bool UpdateService::startRequest(const std::string& url, wxWebRequest::Storage storage) {
    request_ = wxWebSession::GetDefault().CreateRequest(this, wxString::FromUTF8(url));
    if (!request_.IsOk()) {
        last_error_ = U8("Не удалось создать HTTP-запрос (WinHTTP недоступен)");
        return false;
    }
    request_.SetStorage(storage);
    request_.Start();
    return true;
}

bool UpdateService::CheckForUpdate(const std::string& publicUrl,
                                   const std::string& currentVersion,
                                   int currentBuild,
                                   CheckCallback done) {
    if (phase_ != Phase::Idle) {
        last_error_ = U8("Предыдущая операция обновления ещё выполняется");
        return false;
    }
    // Локальная папка тестовых сборок: читаем update.json напрямую.
    const wxString folder = wxString::FromUTF8(publicUrl.c_str());
    if (wxFileName::DirExists(folder)) {
        currentVersion_ = currentVersion;
        currentBuild_ = currentBuild;
        checkCallback_ = std::move(done);
        phase_ = Phase::Idle;
        const wxString manifestPath = folder + wxFILE_SEP_PATH + "update.json";
        if (!wxFile::Exists(manifestPath)) {
            finishCheck(false, false, Manifest(), U8("В локальной папке нет update.json"));
            return true;
        }
        wxFile file;
        if (!file.Open(manifestPath, wxFile::read)) {
            finishCheck(false, false, Manifest(), U8("Не удалось открыть update.json в локальной папке"));
            return true;
        }
        wxString text;
        file.ReadAll(&text, wxConvUTF8);
        file.Close();
        Manifest m; std::string err;
        if (!parseManifest(text.utf8_string(), "", m, err)) {
            finishCheck(false, false, Manifest(), err);
            return true;
        }
        Version cur, cand;
        if (!parseVersion(currentVersion, cur) || !parseVersion(m.version, cand)) {
            finishCheck(false, false, Manifest(), U8("Неверный формат версии"));
            return true;
        }
        const int cmp = compareVersions(cand, cur);
        const bool available = cmp > 0 ||
            (cmp == 0 && m.allowSameVersion && m.build > currentBuild);
        finishCheck(true, available, m, "");
        return true;
    }
    publicUrl_ = yandexdisk::normalizePublicUrl(publicUrl);
    if (!yandexdisk::isValidPublicUrl(publicUrl_)) {
        last_error_ = U8("Не задан или неверен адрес папки обновлений");
        return false;
    }
    Version cur;
    if (!parseVersion(currentVersion, cur)) {
        last_error_ = U8("Неверный формат текущей версии программы");
        return false;
    }

    currentVersion_ = currentVersion;
    checkCallback_ = std::move(done);
    downloadCallback_ = nullptr;
    listingOffset_ = 0;
    listingItems_.clear();
    candidates_.clear();
    candidateIndex_ = 0;
    lastCandidateError_.clear();
    pendingError_.clear();
    cancelling_ = false;
    last_error_.clear();
    phase_ = Phase::Listing;

    if (!startRequest(yandexdisk::resourcesUrl(publicUrl_, 1000, 0),
                      wxWebRequest::Storage_Memory)) {
        phase_ = Phase::Idle;
        checkCallback_ = nullptr;
        return false;
    }
    return true;
}

bool UpdateService::Download(const std::string& publicUrl,
                             const Manifest& manifest,
                             const std::string& destinationFile,
                             DownloadCallback done) {
    if (manifest.version.empty() || manifest.exe.empty()) {
        last_error_ = U8("Некорректное описание обновления");
        return false;
    }
    if (wxFileName::DirExists(wxString::FromUTF8(publicUrl.c_str())))
        return copyLocalFile(publicUrl, manifest.exe, destinationFile, std::move(done));
    return startFileDownload(publicUrl, manifest.version, manifest.exe,
                             destinationFile, std::move(done));
}

bool UpdateService::DownloadHelp(const std::string& publicUrl,
                                 const Manifest& manifest,
                                 const std::string& destinationFile,
                                 DownloadCallback done) {
    if (manifest.version.empty() || !manifest.hasHelp ||
        manifest.help.file.empty()) {
        last_error_ = U8("В описании обновления нет архива справки");
        return false;
    }
    if (wxFileName::DirExists(wxString::FromUTF8(publicUrl.c_str())))
        return copyLocalFile(publicUrl, manifest.help.file, destinationFile, std::move(done));
    return startFileDownload(publicUrl, manifest.version, manifest.help.file,
                             destinationFile, std::move(done));
}

bool UpdateService::DownloadResources(const std::string& publicUrl,
                                      const Manifest& manifest,
                                      const std::string& destinationFile,
                                      DownloadCallback done) {
    if (manifest.version.empty() || !manifest.hasResources ||
        manifest.resources.file.empty()) {
        last_error_ = U8("В описании обновления нет архива ресурсов");
        return false;
    }
    if (wxFileName::DirExists(wxString::FromUTF8(publicUrl.c_str())))
        return copyLocalFile(publicUrl, manifest.resources.file, destinationFile, std::move(done));
    return startFileDownload(publicUrl, manifest.version, manifest.resources.file,
                             destinationFile, std::move(done));
}

bool UpdateService::copyLocalFile(const std::string& folder,
                                  const std::string& name,
                                  const std::string& destinationFile,
                                  DownloadCallback done) {
    if (phase_ != Phase::Idle) {
        last_error_ = U8("Предыдущая операция обновления ещё выполняется");
        return false;
    }
    const wxString src = wxString::FromUTF8(folder.c_str()) + wxFILE_SEP_PATH +
                         wxString::FromUTF8(name.c_str());
    if (!wxFile::Exists(src)) {
        last_error_ = U8("В локальной папке нет файла ") + name;
        return false;
    }
    wxFileName dest(wxString::FromUTF8(destinationFile.c_str()));
    const wxString dir = dest.GetPath();
    if (!wxFileName::DirExists(dir) &&
        !wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        last_error_ = U8("Не удалось создать папку для обновления");
        return false;
    }
    if (!wxCopyFile(src, dest.GetFullPath(), true)) {
        last_error_ = U8("Не удалось скопировать файл из локальной папки");
        return false;
    }
    phase_ = Phase::Idle;
    if (done) done(true, destinationFile, "");
    return true;
}

bool UpdateService::startFileDownload(const std::string& publicUrl,
                                      const std::string& version,
                                      const std::string& remoteName,
                                      const std::string& destinationFile,
                                      DownloadCallback done) {
    if (phase_ != Phase::Idle) {
        last_error_ = U8("Предыдущая операция обновления ещё выполняется");
        return false;
    }
    publicUrl_ = yandexdisk::normalizePublicUrl(publicUrl);
    if (!yandexdisk::isValidPublicUrl(publicUrl_)) {
        last_error_ = U8("Не задан или неверен адрес папки обновлений");
        return false;
    }
    wxFileName dest(wxString::FromUTF8(destinationFile));
    const wxString dir = dest.GetPath();
    if (dir.empty()) {
        last_error_ = U8("Не задан путь для скачивания обновления");
        return false;
    }
    if (!wxFileName::DirExists(dir) &&
        !wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        last_error_ = U8("Не удалось создать папку для скачивания обновления");
        return false;
    }

    downloadDest_ = destinationFile;
    downloadCallback_ = std::move(done);
    checkCallback_ = nullptr;
    downloadHref_.clear();
    pendingError_.clear();
    cancelling_ = false;
    last_error_.clear();
    phase_ = Phase::ExeHref;

    const std::string path = "/" + version + "/" + remoteName;
    if (!startRequest(yandexdisk::downloadApiUrl(publicUrl_, path),
                      wxWebRequest::Storage_Memory)) {
        phase_ = Phase::Idle;
        downloadCallback_ = nullptr;
        return false;
    }
    return true;
}

void UpdateService::Cancel() {
    if (phase_ == Phase::Idle) return;
    cancelling_ = true;
    if (request_.IsOk()) {
        request_.Cancel();
        return;
    }
    if (IsDownloading())
        finishDownload(false, U8("Операция отменена"));
    else
        finishCheck(false, false, Manifest(), U8("Операция отменена"));
}

void UpdateService::finishCheck(bool ok, bool available, const Manifest& latest,
                                const std::string& error) {
    phase_ = Phase::Idle;
    request_ = wxWebRequest();
    cancelling_ = false;
    CheckCallback cb = std::move(checkCallback_);
    checkCallback_ = nullptr;
    downloadCallback_ = nullptr;
    if (!cb) return;

    CheckResult result;
    result.ok = ok;
    result.available = available;
    result.latest = latest;
    result.currentVersion = currentVersion_;
    result.error = error;
    cb(result);
}

void UpdateService::finishDownload(bool ok, const std::string& error) {
    phase_ = Phase::Idle;
    request_ = wxWebRequest();
    cancelling_ = false;
    const std::string dest = downloadDest_;
    DownloadCallback cb = std::move(downloadCallback_);
    downloadCallback_ = nullptr;
    checkCallback_ = nullptr;
    if (!cb) return;
    cb(ok, ok ? dest : std::string(), error);
}

void UpdateService::startNextCandidate() {
    if (candidateIndex_ >= candidates_.size()) {
        if (candidates_.empty()) {
            finishCheck(true, false, Manifest(), "");
        } else {
            std::string msg = lastCandidateError_;
            if (msg.empty())
                msg = U8("На сервере нет корректного описания обновления (update.json)");
            else
                msg = U8("На сервере нет корректного описания обновления (update.json). "
                         "Последняя ошибка: ") + msg;
            finishCheck(false, false, Manifest(), msg);
        }
        return;
    }

    phase_ = Phase::ManifestHref;
    const std::string path = "/" + candidates_[candidateIndex_].folder + "/update.json";
    if (!startRequest(yandexdisk::downloadApiUrl(publicUrl_, path),
                      wxWebRequest::Storage_Memory)) {
        finishCheck(false, false, Manifest(), last_error_);
    }
}

void UpdateService::skipCandidate() {
    ++candidateIndex_;
    startNextCandidate();
}

void UpdateService::onWebState(wxWebRequestEvent& evt) {
    if (phase_ == Phase::Idle) return;
    const wxWebRequest::State state = evt.GetState();
    if (state == wxWebRequest::State_Active || state == wxWebRequest::State_Idle)
        return;

    if (state == wxWebRequest::State_Unauthorized) {
        pendingError_ = U8("Сервер требует авторизацию: папка должна быть публичной");
        cancelling_ = true;
        request_.Cancel();
        return;
    }
    if (state == wxWebRequest::State_Failed) {
        // HTTP-ошибки (404, 500 и т.п.) wxWidgets тоже присылает как Failed,
        // но с валидным ответом и кодом статуса. Для нас это обычный
        // завершённый запрос: например, 404 у update.json = неполная папка.
        const wxWebResponse failedResponse = evt.GetResponse();
        if (failedResponse.IsOk() && failedResponse.GetStatus() > 0) {
            handleCompleted(evt);
            return;
        }
        std::string msg = U8("Ошибка сети");
        if (!evt.GetErrorDescription().empty())
            msg += ": " + evt.GetErrorDescription().utf8_string();
        if (IsDownloading()) finishDownload(false, msg);
        else finishCheck(false, false, Manifest(), msg);
        return;
    }
    if (state == wxWebRequest::State_Cancelled) {
        const std::string msg = pendingError_.empty()
                                    ? U8("Операция отменена") : pendingError_;
        if (IsDownloading()) finishDownload(false, msg);
        else finishCheck(false, false, Manifest(), msg);
        return;
    }
    if (state == wxWebRequest::State_Completed)
        handleCompleted(evt);
}

void UpdateService::handleCompleted(wxWebRequestEvent& evt) {
    const wxWebResponse response = evt.GetResponse();
    const int status = response.IsOk() ? response.GetStatus() : 0;
    // Завершённый запрос больше не наш текущий. Следующий запрос (если он
    // понадобится) создаём уже с чистым request_, не внутри старого события.
    request_ = wxWebRequest();

    if (phase_ == Phase::Listing) {
        if (status != 200) {
            finishCheck(false, false, Manifest(),
                        httpError(status) + U8(" при получении списка папок"));
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 16 * 1024 * 1024)) {
            finishCheck(false, false, Manifest(), error);
            return;
        }
        yandexdisk::PublicListing listing;
        if (!yandexdisk::parseListing(body, listing, error)) {
            finishCheck(false, false, Manifest(), error);
            return;
        }
        for (const auto& item : listing.items)
            listingItems_.push_back(item);

        const int nextOffset = listingOffset_ + static_cast<int>(listing.items.size());
        const int total = std::max(listing.total, nextOffset);
        if (!listing.items.empty() && nextOffset < total) {
            listingOffset_ = nextOffset;
            phase_ = Phase::Listing;
            if (!startRequest(yandexdisk::resourcesUrl(publicUrl_, 1000, listingOffset_),
                              wxWebRequest::Storage_Memory)) {
                finishCheck(false, false, Manifest(), last_error_);
            }
            return;
        }

        candidates_.clear();
        for (const auto& item : listingItems_) {
            if (item.type != "dir") continue;
            Version v;
            if (!isVersionFolderName(item.name) ||
                !parseVersion(item.name, v)) continue;
            candidates_.push_back(Candidate{ item.name, v });
        }
        std::sort(candidates_.begin(), candidates_.end(),
                  [](const Candidate& a, const Candidate& b) {
                      return compareVersions(a.version, b.version) > 0;
                  });
        candidateIndex_ = 0;
        lastCandidateError_.clear();
        if (candidates_.empty())
            finishCheck(true, false, Manifest(), "");
        else
            startNextCandidate();
        return;
    }

    if (phase_ == Phase::ManifestHref) {
        if (status != 200) {
            lastCandidateError_ = httpError(status) + U8(" для update.json");
            skipCandidate();
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 1024 * 1024)) {
            lastCandidateError_ = error;
            skipCandidate();
            return;
        }
        std::string href;
        if (!yandexdisk::parseDownloadHref(body, href, error)) {
            lastCandidateError_ = error;
            skipCandidate();
            return;
        }
        phase_ = Phase::ManifestData;
        if (!startRequest(href, wxWebRequest::Storage_Memory)) {
            lastCandidateError_ = last_error_;
            skipCandidate();
        }
        return;
    }

    if (phase_ == Phase::ManifestData) {
        if (status != 200) {
            lastCandidateError_ = httpError(status) + U8(" для update.json");
            skipCandidate();
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 512 * 1024)) {
            lastCandidateError_ = error;
            skipCandidate();
            return;
        }
        Manifest manifest;
        if (!parseManifest(body, candidates_[candidateIndex_].folder, manifest, error)) {
            lastCandidateError_ = error;
            skipCandidate();
            return;
        }
        Version cur, cand;
        parseVersion(currentVersion_, cur);
        parseVersion(manifest.version, cand);
        finishCheck(true, compareVersions(cand, cur) > 0, manifest, "");
        return;
    }

    if (phase_ == Phase::ExeHref) {
        if (status != 200) {
            finishDownload(false, httpError(status) +
                                      U8(" при получении ссылки на скачивание"));
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 1024 * 1024)) {
            finishDownload(false, error);
            return;
        }
        if (!yandexdisk::parseDownloadHref(body, downloadHref_, error)) {
            finishDownload(false, error);
            return;
        }
        phase_ = Phase::ExeData;
        if (!startRequest(downloadHref_, wxWebRequest::Storage_File))
            finishDownload(false, last_error_);
        return;
    }

    if (phase_ == Phase::ExeData) {
        if (status != 200) {
            finishDownload(false, httpError(status) + U8(" при скачивании файла"));
            return;
        }
        const wxString dataFile = evt.GetDataFile();
        if (dataFile.empty()) {
            finishDownload(false, U8("Сервер не вернул файл обновления"));
            return;
        }
        if (!replaceDownloadedFile(dataFile, wxString::FromUTF8(downloadDest_))) {
            finishDownload(false, U8("Не удалось сохранить скачанный файл обновления"));
            return;
        }
        finishDownload(true, "");
    }
}

} // namespace updates
