#pragma once

#include <wx/event.h>
#include <wx/webrequest.h>

#include <functional>
#include <string>
#include <vector>

#include "services/UpdateInfo.h"
#include "services/YandexDisk.h"

// Асинхронные сетевые операции обновления (wxWebRequest/WinHTTP):
// проверка публичной папки Яндекс.Диска и скачивание exe / help.zip.
// Callback-и вызываются в GUI-потоке.
namespace updates {

struct CheckResult {
    bool ok = false;             // проверка выполнена (нет сетевой/серверной ошибки)
    bool available = false;      // на сервере версия новее текущей
    Manifest latest;             // самый старший валидный манифест (может быть пустым)
    std::string currentVersion;
    std::string error;           // UTF-8, заполнено при ok=false
};

class UpdateService : public wxEvtHandler {
public:
    using CheckCallback = std::function<void(const CheckResult&)>;
    using DownloadCallback =
        std::function<void(bool ok, const std::string& filePath, const std::string& error)>;

    UpdateService();
    ~UpdateService() override;

    UpdateService(const UpdateService&) = delete;
    UpdateService& operator=(const UpdateService&) = delete;

    bool IsBusy() const { return phase_ != Phase::Idle; }
    bool IsDownloading() const {
        return phase_ == Phase::ExeHref || phase_ == Phase::ExeData;
    }
    bool IsCancelling() const { return cancelling_; }

    long long BytesReceived() const;
    long long BytesExpected() const;

    // true — операция запущена, результат придёт через done.
    // false — запустить не удалось; причина в lastError().
    bool CheckForUpdate(const std::string& publicUrl,
                        const std::string& currentVersion,
                        int currentBuild,
                        CheckCallback done);

    // Скачивает exe из папки <manifest.version> в destinationFile.
    // Размер и SHA-256 проверяет вызывающая сторона после успешного скачивания.
    bool Download(const std::string& publicUrl,
                  const Manifest& manifest,
                  const std::string& destinationFile,
                  DownloadCallback done);

    // Скачивает help.zip из папки <manifest.version> (если он есть в манифесте).
    bool DownloadHelp(const std::string& publicUrl,
                      const Manifest& manifest,
                      const std::string& destinationFile,
                      DownloadCallback done);

    // Скачивает resources.zip (справка, звуки, стартовые справочники).
    bool DownloadResources(const std::string& publicUrl,
                           const Manifest& manifest,
                           const std::string& destinationFile,
                           DownloadCallback done);

    // Отмена активной операции; придёт обычный callback с ошибкой «отменено».
    void Cancel();

    const std::string& lastError() const { return last_error_; }

private:
    enum class Phase {
        Idle,
        Listing,
        ManifestHref,
        ManifestData,
        ExeHref,
        ExeData
    };

    struct Candidate {
        std::string folder;
        Version version;
    };

    void onWebState(wxWebRequestEvent& evt);
    void handleCompleted(wxWebRequestEvent& evt);

    bool startRequest(const std::string& url, wxWebRequest::Storage storage);
    bool finishRequest();
    bool startFileDownload(const std::string& publicUrl,
                           const std::string& version,
                           const std::string& remoteName,
                           const std::string& destinationFile,
                           DownloadCallback done);

    void startNextCandidate();
    void skipCandidate();

    void finishCheck(bool ok, bool available, const Manifest& latest,
                     const std::string& error);
    void finishDownload(bool ok, const std::string& error);
    bool copyLocalFile(const std::string& folder, const std::string& name,
                       const std::string& destinationFile, DownloadCallback done);

    Phase phase_ = Phase::Idle;
    wxWebRequest request_;
    bool cancelling_ = false;
    std::string pendingError_;
    std::string last_error_;

    std::string publicUrl_;
    std::string currentVersion_;
    int currentBuild_ = 0;
    CheckCallback checkCallback_;
    DownloadCallback downloadCallback_;

    // Проверка
    int listingOffset_ = 0;
    std::vector<yandexdisk::PublicItem> listingItems_;
    std::vector<Candidate> candidates_;
    size_t candidateIndex_ = 0;
    std::string lastCandidateError_;

    // Скачивание
    std::string downloadDest_;
    std::string downloadHref_;
};

} // namespace updates
