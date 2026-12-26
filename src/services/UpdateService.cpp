#include "services/UpdateService.h"
#include "services/UpdateInstaller.h"

#include <wx/app.h>
#include <wx/file.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/string.h>
#include <wx/utils.h>

#include <algorithm>
#include <cctype>
#include <utility>

namespace updates {

namespace {

std::string U8(const char* s) { return wxString(s).utf8_string(); }

std::string trimCopy(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string httpError(int status) {
    return wxString::Format("Сервер вернул HTTP %d", status).utf8_string();
}

std::string joinUrl(const std::string& base, const std::string& path) {
    std::string result = trimCopy(base);
    while (!result.empty() && result.back() == '/') result.pop_back();
    std::string tail = path;
    while (!tail.empty() && tail.front() == '/') tail.erase(tail.begin());
    return result + "/" + tail;
}

std::string sourceTitle(const UpdateSource& source) {
    if (!source.label.empty()) return source.label;
    if (!source.location.empty()) return source.location;
    return U8("Источник");
}

bool sameSource(const UpdateSource& a, const UpdateSource& b) {
    return a.kind == b.kind && a.location == b.location;
}

std::string combinedErrors(const std::string& title,
                           const std::vector<std::string>& errors) {
    std::string result = title;
    for (const auto& error : errors)
        result += "\n• " + error;
    return result;
}

bool manifestIsHigher(const Manifest& candidate, const Manifest& current) {
    Version a, b;
    if (!parseVersion(candidate.version, a)) return false;
    if (!parseVersion(current.version, b)) return true;
    const int cmp = compareVersions(a, b);
    if (cmp != 0) return cmp > 0;
    return candidate.build > current.build;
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

const char* kOwnServerUpdates = "https://hc.cnclink.ru/updates/";
const char* kYandexUpdates = "https://disk.yandex.ru/d/rlLCFFazr-DsmA";

} // namespace

std::vector<UpdateSource> defaultUpdateSources(const std::string& localFolder) {
    std::vector<UpdateSource> sources;
    const std::string local = trimCopy(localFolder);
    if (!local.empty())
        sources.push_back(UpdateSource{UpdateSource::Kind::LocalFolder, local,
                                       U8("Локальная папка")});
    sources.push_back(UpdateSource{UpdateSource::Kind::HttpStatic,
                                   U8(kOwnServerUpdates), U8("hc.cnclink.ru")});
    sources.push_back(UpdateSource{UpdateSource::Kind::YandexPublic,
                                   U8(kYandexUpdates), U8("Яндекс.Диск")});
    return sources;
}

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

bool UpdateService::isDownloadPhase() const {
    return phase_ == Phase::PackageHref || phase_ == Phase::PackageData;
}

bool UpdateService::CheckForUpdate(const std::vector<UpdateSource>& sources,
                                   const std::string& currentVersion,
                                   int currentBuild,
                                   CheckCallback done) {
    if (phase_ != Phase::Idle) {
        last_error_ = U8("Предыдущая операция обновления ещё выполняется");
        return false;
    }
    Version cur;
    if (!parseVersion(currentVersion, cur)) {
        last_error_ = U8("Неверный формат текущей версии программы");
        return false;
    }
    if (sources.empty()) {
        last_error_ = U8("Не заданы источники обновлений");
        return false;
    }

    currentVersion_ = currentVersion;
    currentBuild_ = currentBuild;
    checkCallback_ = std::move(done);
    downloadCallback_ = nullptr;
    sources_ = sources;
    sourceIndex_ = 0;
    sourceError_.clear();
    sourceErrors_.clear();
    haveValidManifest_ = false;
    bestManifest_ = Manifest();
    bestSource_ = UpdateSource();
    listingOffset_ = 0;
    listingItems_.clear();
    candidates_.clear();
    candidateIndex_ = 0;
    lastCandidateError_.clear();
    pendingError_.clear();
    cancelling_ = false;
    last_error_.clear();
    phase_ = Phase::Idle;

    startSource(0);
    return true;
}

void UpdateService::startSource(size_t index) {
    sourceIndex_ = index;
    sourceError_.clear();
    if (sourceIndex_ >= sources_.size()) {
        finishSources();
        return;
    }

    const UpdateSource source = sources_[sourceIndex_];
    if (source.kind == UpdateSource::Kind::LocalFolder) {
        const wxString folder = wxString::FromUTF8(source.location);
        if (source.location.empty() || !wxFileName::DirExists(folder)) {
            failSource(U8("папка не найдена"));
            return;
        }
        const wxString manifestPath = folder + wxFILE_SEP_PATH + "update.json";
        if (!wxFileExists(manifestPath)) {
            failSource(U8("в папке нет update.json"));
            return;
        }
        wxFile file;
        if (!file.Open(manifestPath, wxFile::read)) {
            failSource(U8("не удалось открыть update.json"));
            return;
        }
        wxString text;
        file.ReadAll(&text, wxConvUTF8);
        file.Close();
        Manifest manifest;
        std::string error;
        if (!parseManifest(text.utf8_string(), "", manifest, error)) {
            failSource(error);
            return;
        }
        considerManifest(manifest);
        return;
    }

    if (source.kind == UpdateSource::Kind::HttpStatic) {
        phase_ = Phase::StaticManifest;
        if (!startRequest(joinUrl(source.location, "update.json"),
                          wxWebRequest::Storage_Memory)) {
            failSource(last_error_);
        }
        return;
    }

    // Яндекс.Диск: сначала пробуем новый формат (update.json в корне
    // публичной папки). Если его нет — переходим к старому листингу папок.
    phase_ = Phase::YandexRootHref;
    if (!startRequest(yandexdisk::downloadApiUrl(source.location, "/update.json"),
                      wxWebRequest::Storage_Memory)) {
        startYandexLegacyListing();
    }
}

void UpdateService::startYandexLegacyListing() {
    phase_ = Phase::Listing;
    listingOffset_ = 0;
    listingItems_.clear();
    candidates_.clear();
    candidateIndex_ = 0;
    lastCandidateError_.clear();
    const UpdateSource& source = sources_[sourceIndex_];
    if (!startRequest(yandexdisk::resourcesUrl(source.location, 1000, 0),
                      wxWebRequest::Storage_Memory)) {
        failSource(last_error_);
    }
}

void UpdateService::considerManifest(const Manifest& manifest) {
    Version current;
    parseVersion(currentVersion_, current);
    const UpdateSource source = sources_[sourceIndex_];

    if (isNewerManifest(manifest, current, currentBuild_)) {
        if (!manifest.hasPackage) {
            failSource(U8("доступна версия ") + manifest.version +
                       U8(" в устаревшем формате без единого пакета"));
            return;
        }
        finishCheck(true, true, manifest, source, "");
        return;
    }

    if (manifest.version.empty()) {
        haveValidManifest_ = true;
    } else {
        if (!haveValidManifest_ || manifestIsHigher(manifest, bestManifest_)) {
            bestManifest_ = manifest;
            bestSource_ = source;
        }
        haveValidManifest_ = true;
    }
    startSource(sourceIndex_ + 1);
}

void UpdateService::failSource(const std::string& error) {
    request_ = wxWebRequest();
    cancelling_ = false;
    pendingError_.clear();
    const std::string label = sourceIndex_ < sources_.size()
                                  ? sourceTitle(sources_[sourceIndex_])
                                  : U8("Источник");
    sourceErrors_.push_back(label + ": " +
                            (error.empty() ? U8("неизвестная ошибка") : error));
    startSource(sourceIndex_ + 1);
}

void UpdateService::finishSources() {
    if (haveValidManifest_) {
        finishCheck(true, false, bestManifest_, bestSource_, "");
        return;
    }
    const std::string error = combinedErrors(
        U8("Не удалось проверить обновления ни в одном источнике."), sourceErrors_);
    finishCheck(false, false, Manifest(), UpdateSource(), error);
}

void UpdateService::startNextLegacyCandidate() {
    if (candidateIndex_ >= candidates_.size()) {
        std::string msg = lastCandidateError_;
        if (msg.empty())
            msg = U8("в публичной папке нет корректного update.json");
        failSource(msg);
        return;
    }
    phase_ = Phase::ManifestHref;
    const UpdateSource& source = sources_[sourceIndex_];
    const std::string path = "/" + candidates_[candidateIndex_].folder + "/update.json";
    if (!startRequest(yandexdisk::downloadApiUrl(source.location, path),
                      wxWebRequest::Storage_Memory)) {
        failSource(last_error_);
    }
}

void UpdateService::skipLegacyCandidate() {
    ++candidateIndex_;
    startNextLegacyCandidate();
}

bool UpdateService::DownloadPackage(const std::vector<UpdateSource>& sources,
                                    const UpdateSource& preferred,
                                    const Manifest& manifest,
                                    const std::string& destinationFile,
                                    DownloadCallback done) {
    if (phase_ != Phase::Idle) {
        last_error_ = U8("Предыдущая операция обновления ещё выполняется");
        return false;
    }
    if (manifest.version.empty() || !manifest.hasPackage ||
        manifest.package.file.empty()) {
        last_error_ = U8("Некорректное описание обновления");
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

    downloadManifest_ = manifest;
    downloadDest_ = destinationFile;
    downloadCallback_ = std::move(done);
    checkCallback_ = nullptr;
    downloadSources_.clear();
    if (preferred.kind == UpdateSource::Kind::LocalFolder ||
        preferred.kind == UpdateSource::Kind::HttpStatic ||
        preferred.kind == UpdateSource::Kind::YandexPublic) {
        if (!preferred.location.empty())
            downloadSources_.push_back(preferred);
    }
    for (const auto& source : sources) {
        if (source.location.empty()) continue;
        bool already = false;
        for (const auto& added : downloadSources_)
            if (sameSource(added, source)) already = true;
        if (!already) downloadSources_.push_back(source);
    }
    if (downloadSources_.empty()) {
        last_error_ = U8("Не заданы источники для скачивания обновления");
        return false;
    }

    downloadSourceIndex_ = 0;
    downloadSourceErrors_.clear();
    downloadHref_.clear();
    pendingError_.clear();
    cancelling_ = false;
    last_error_.clear();
    phase_ = Phase::Idle;

    startNextDownloadSource();
    return true;
}

void UpdateService::startNextDownloadSource() {
    if (downloadSourceIndex_ >= downloadSources_.size()) {
        finishDownload(false, combinedErrors(
            U8("Не удалось скачать пакет обновления."), downloadSourceErrors_));
        return;
    }

    const UpdateSource source = downloadSources_[downloadSourceIndex_];
    downloadHref_.clear();

    if (source.kind == UpdateSource::Kind::LocalFolder) {
        const wxString folder = wxString::FromUTF8(source.location);
        const wxString packagePath = folder + wxFILE_SEP_PATH +
            wxString::FromUTF8(downloadManifest_.version) + wxFILE_SEP_PATH +
            wxString::FromUTF8(downloadManifest_.package.file);
        if (!wxFileName::DirExists(folder) || !wxFileExists(packagePath)) {
            failDownloadSource(U8("файл пакета не найден в локальной папке"));
            return;
        }
        if (!wxCopyFile(packagePath, wxString::FromUTF8(downloadDest_), true)) {
            failDownloadSource(U8("не удалось скопировать пакет из локальной папки"));
            return;
        }
        wxString verifyError;
        if (!VerifyFile(wxString::FromUTF8(downloadDest_),
                        downloadManifest_.package.size,
                        downloadManifest_.package.sha256, verifyError)) {
            wxRemoveFile(wxString::FromUTF8(downloadDest_));
            failDownloadSource("проверка пакета: " + verifyError.utf8_string());
            return;
        }
        finishDownload(true, "");
        return;
    }

    const std::string packagePath = "/" + downloadManifest_.version + "/" +
                                    downloadManifest_.package.file;
    if (source.kind == UpdateSource::Kind::HttpStatic) {
        phase_ = Phase::PackageData;
        if (!startRequest(joinUrl(source.location, packagePath),
                          wxWebRequest::Storage_File)) {
            failDownloadSource(last_error_);
        }
        return;
    }

    phase_ = Phase::PackageHref;
    if (!startRequest(yandexdisk::downloadApiUrl(source.location, packagePath),
                      wxWebRequest::Storage_Memory)) {
        failDownloadSource(last_error_);
    }
}

void UpdateService::failDownloadSource(const std::string& error) {
    request_ = wxWebRequest();
    cancelling_ = false;
    pendingError_.clear();
    const std::string label = downloadSourceIndex_ < downloadSources_.size()
                                  ? sourceTitle(downloadSources_[downloadSourceIndex_])
                                  : U8("Источник");
    downloadSourceErrors_.push_back(label + ": " +
                                    (error.empty() ? U8("неизвестная ошибка") : error));
    ++downloadSourceIndex_;
    startNextDownloadSource();
}

void UpdateService::Cancel() {
    if (phase_ == Phase::Idle) return;
    cancelling_ = true;
    if (request_.IsOk()) {
        request_.Cancel();
        return;
    }
    if (isDownloadPhase())
        finishDownload(false, U8("Операция отменена"));
    else
        finishCheck(false, false, Manifest(), UpdateSource(), U8("Операция отменена"));
}

void UpdateService::finishCheck(bool ok, bool available, const Manifest& latest,
                                const UpdateSource& source, const std::string& error) {
    phase_ = Phase::Idle;
    request_ = wxWebRequest();
    cancelling_ = false;
    pendingError_.clear();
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
    result.source = source;
    cb(result);
}

void UpdateService::finishDownload(bool ok, const std::string& error) {
    phase_ = Phase::Idle;
    request_ = wxWebRequest();
    cancelling_ = false;
    pendingError_.clear();
    const std::string dest = downloadDest_;
    DownloadCallback cb = std::move(downloadCallback_);
    downloadCallback_ = nullptr;
    checkCallback_ = nullptr;
    if (!cb) return;
    cb(ok, ok ? dest : std::string(), error);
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
        // но с валидным ответом и кодом статуса.
        const wxWebResponse failedResponse = evt.GetResponse();
        if (failedResponse.IsOk() && failedResponse.GetStatus() > 0) {
            handleCompleted(evt);
            return;
        }
        std::string msg = U8("Ошибка сети");
        if (!evt.GetErrorDescription().empty())
            msg += ": " + evt.GetErrorDescription().utf8_string();
        if (isDownloadPhase()) failDownloadSource(msg);
        else failSource(msg);
        return;
    }
    if (state == wxWebRequest::State_Cancelled) {
        if (!pendingError_.empty()) {
            const std::string msg = pendingError_;
            pendingError_.clear();
            if (isDownloadPhase()) failDownloadSource(msg);
            else failSource(msg);
            return;
        }
        const std::string msg = U8("Операция отменена");
        if (isDownloadPhase()) finishDownload(false, msg);
        else finishCheck(false, false, Manifest(), UpdateSource(), msg);
        return;
    }
    if (state == wxWebRequest::State_Completed)
        handleCompleted(evt);
}

void UpdateService::handleCompleted(wxWebRequestEvent& evt) {
    const wxWebResponse response = evt.GetResponse();
    const int status = response.IsOk() ? response.GetStatus() : 0;
    // Завершённый запрос больше не наш текущий. Следующий запрос создаём уже
    // с чистым request_, не внутри старого события.
    request_ = wxWebRequest();

    if (phase_ == Phase::StaticManifest) {
        if (status != 200) {
            failSource(httpError(status) + U8(" для update.json"));
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 1024 * 1024)) {
            failSource(error);
            return;
        }
        Manifest manifest;
        if (!parseManifest(body, "", manifest, error)) {
            failSource(error);
            return;
        }
        considerManifest(manifest);
        return;
    }

    if (phase_ == Phase::YandexRootHref) {
        if (status != 200) {
            startYandexLegacyListing();
            return;
        }
        std::string body, error, href;
        if (!readResponseBody(response, body, error, 1024 * 1024) ||
            !yandexdisk::parseDownloadHref(body, href, error)) {
            startYandexLegacyListing();
            return;
        }
        phase_ = Phase::YandexRootData;
        if (!startRequest(href, wxWebRequest::Storage_Memory))
            startYandexLegacyListing();
        return;
    }

    if (phase_ == Phase::YandexRootData) {
        if (status != 200) {
            startYandexLegacyListing();
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 1024 * 1024)) {
            startYandexLegacyListing();
            return;
        }
        Manifest manifest;
        if (!parseManifest(body, "", manifest, error)) {
            startYandexLegacyListing();
            return;
        }
        considerManifest(manifest);
        return;
    }

    if (phase_ == Phase::Listing) {
        if (status != 200) {
            failSource(httpError(status) + U8(" при получении списка папок"));
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 16 * 1024 * 1024)) {
            failSource(error);
            return;
        }
        yandexdisk::PublicListing listing;
        if (!yandexdisk::parseListing(body, listing, error)) {
            failSource(error);
            return;
        }
        for (const auto& item : listing.items)
            listingItems_.push_back(item);

        const int nextOffset = listingOffset_ + static_cast<int>(listing.items.size());
        const int total = std::max(listing.total, nextOffset);
        if (!listing.items.empty() && nextOffset < total) {
            listingOffset_ = nextOffset;
            phase_ = Phase::Listing;
            const UpdateSource& source = sources_[sourceIndex_];
            if (!startRequest(yandexdisk::resourcesUrl(source.location, 1000, listingOffset_),
                              wxWebRequest::Storage_Memory)) {
                failSource(last_error_);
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
        if (candidates_.empty()) {
            haveValidManifest_ = true;
            startSource(sourceIndex_ + 1);
        } else {
            startNextLegacyCandidate();
        }
        return;
    }

    if (phase_ == Phase::ManifestHref) {
        if (status != 200) {
            lastCandidateError_ = httpError(status) + U8(" для update.json");
            skipLegacyCandidate();
            return;
        }
        std::string body, error, href;
        if (!readResponseBody(response, body, error, 1024 * 1024)) {
            lastCandidateError_ = error;
            skipLegacyCandidate();
            return;
        }
        if (!yandexdisk::parseDownloadHref(body, href, error)) {
            lastCandidateError_ = error;
            skipLegacyCandidate();
            return;
        }
        phase_ = Phase::ManifestData;
        if (!startRequest(href, wxWebRequest::Storage_Memory)) {
            lastCandidateError_ = last_error_;
            skipLegacyCandidate();
        }
        return;
    }

    if (phase_ == Phase::ManifestData) {
        if (status != 200) {
            lastCandidateError_ = httpError(status) + U8(" для update.json");
            skipLegacyCandidate();
            return;
        }
        std::string body, error;
        if (!readResponseBody(response, body, error, 512 * 1024)) {
            lastCandidateError_ = error;
            skipLegacyCandidate();
            return;
        }
        Manifest manifest;
        if (!parseManifest(body, candidates_[candidateIndex_].folder, manifest, error)) {
            lastCandidateError_ = error;
            skipLegacyCandidate();
            return;
        }
        considerManifest(manifest);
        return;
    }

    if (phase_ == Phase::PackageHref) {
        if (status != 200) {
            failDownloadSource(httpError(status) +
                               U8(" при получении ссылки на пакет"));
            return;
        }
        std::string body, error, href;
        if (!readResponseBody(response, body, error, 1024 * 1024)) {
            failDownloadSource(error);
            return;
        }
        if (!yandexdisk::parseDownloadHref(body, href, error)) {
            failDownloadSource(error);
            return;
        }
        downloadHref_ = href;
        phase_ = Phase::PackageData;
        if (!startRequest(href, wxWebRequest::Storage_File))
            failDownloadSource(last_error_);
        return;
    }

    if (phase_ == Phase::PackageData) {
        if (status != 200) {
            failDownloadSource(httpError(status) + U8(" при скачивании пакета"));
            return;
        }
        const wxString dataFile = evt.GetDataFile();
        if (dataFile.empty()) {
            failDownloadSource(U8("Сервер не вернул файл пакета обновления"));
            return;
        }
        wxString verifyError;
        if (!VerifyFile(dataFile, downloadManifest_.package.size,
                        downloadManifest_.package.sha256, verifyError)) {
            wxRemoveFile(dataFile);
            failDownloadSource(U8("проверка пакета: ") + verifyError.utf8_string());
            return;
        }
        if (!replaceDownloadedFile(dataFile, wxString::FromUTF8(downloadDest_))) {
            wxRemoveFile(dataFile);
            failDownloadSource(U8("Не удалось сохранить скачанный пакет обновления"));
            return;
        }
        finishDownload(true, "");
    }
}

} // namespace updates
