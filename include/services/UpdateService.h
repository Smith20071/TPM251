#pragma once

#include <wx/event.h>
#include <wx/webrequest.h>

#include <functional>
#include <string>
#include <vector>

#include "services/UpdateInfo.h"
#include "services/YandexDisk.h"

// Асинхронные сетевые операции обновления (wxWebRequest/WinHTTP):
// источники проверяются по порядку local -> hc.cnclink.ru -> Яндекс.Диск.
// Используется первый источник, который предлагает обновление новее
// установленного; скачивается единый ZIP-пакет. Callback-и — в GUI-потоке.
namespace updates {

struct UpdateSource {
    enum class Kind { LocalFolder, HttpStatic, YandexPublic };
    Kind kind = Kind::HttpStatic;
    std::string location;  // путь к папке либо базовый URL
    std::string label;     // для журнала и интерфейса
};

// Встроенный порядок источников: локальная папка (если задана), наш сервер,
// публичная папка Яндекс.Диска.
std::vector<UpdateSource> defaultUpdateSources(const std::string& localFolder);

struct CheckResult {
    bool ok = false;             // проверка выполнена (нет сетевой/серверной ошибки)
    bool available = false;      // на сервере версия новее текущей
    Manifest latest;             // самый старший валидный манифест (может быть пустым)
    std::string currentVersion;
    std::string error;           // UTF-8, заполнено при ok=false
    UpdateSource source;         // откуда взят манифест обновления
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
        return phase_ == Phase::PackageHref || phase_ == Phase::PackageData;
    }
    bool IsCancelling() const { return cancelling_; }

    long long BytesReceived() const;
    long long BytesExpected() const;

    // true — операция запущена или завершилась синхронно (локальная папка);
    // результат придёт через done. false — запустить не удалось; причина в lastError().
    bool CheckForUpdate(const std::vector<UpdateSource>& sources,
                        const std::string& currentVersion,
                        int currentBuild,
                        CheckCallback done);

    // Скачивает единый ZIP-пакет в destinationFile. Сначала пробует источник
    // preferred (он дал манифест), затем остальные зеркала из sources для того
    // же version/package.file. Размер и SHA-256 проверяются до успеха.
    bool DownloadPackage(const std::vector<UpdateSource>& sources,
                         const UpdateSource& preferred,
                         const Manifest& manifest,
                         const std::string& destinationFile,
                         DownloadCallback done);

    // Отмена активной операции; придёт обычный callback с ошибкой «отменено».
    void Cancel();

    const std::string& lastError() const { return last_error_; }

private:
    enum class Phase {
        Idle,
        StaticManifest,
        YandexRootHref,
        YandexRootData,
        Listing,
        ManifestHref,
        ManifestData,
        PackageHref,
        PackageData
    };

    struct Candidate {
        std::string folder;
        Version version;
    };

    void onWebState(wxWebRequestEvent& evt);
    void handleCompleted(wxWebRequestEvent& evt);

    bool startRequest(const std::string& url, wxWebRequest::Storage storage);
    bool isDownloadPhase() const;

    void startSource(size_t index);
    void startYandexLegacyListing();
    void considerManifest(const Manifest& manifest);
    void failSource(const std::string& error);
    void finishSources();
    void startNextLegacyCandidate();
    void skipLegacyCandidate();

    void startNextDownloadSource();
    void failDownloadSource(const std::string& error);

    void finishCheck(bool ok, bool available, const Manifest& latest,
                     const UpdateSource& source, const std::string& error);
    void finishDownload(bool ok, const std::string& error);

    Phase phase_ = Phase::Idle;
    wxWebRequest request_;
    bool cancelling_ = false;
    std::string pendingError_;
    std::string last_error_;

    std::string currentVersion_;
    int currentBuild_ = 0;
    CheckCallback checkCallback_;
    DownloadCallback downloadCallback_;

    // Проверка
    std::vector<UpdateSource> sources_;
    size_t sourceIndex_ = 0;
    std::string sourceError_;
    std::vector<std::string> sourceErrors_;
    bool haveValidManifest_ = false;
    Manifest bestManifest_;
    UpdateSource bestSource_;
    int listingOffset_ = 0;
    std::vector<yandexdisk::PublicItem> listingItems_;
    std::vector<Candidate> candidates_;
    size_t candidateIndex_ = 0;
    std::string lastCandidateError_;

    // Скачивание единого пакета
    std::vector<UpdateSource> downloadSources_;
    size_t downloadSourceIndex_ = 0;
    Manifest downloadManifest_;
    std::vector<std::string> downloadSourceErrors_;
    std::string downloadDest_;
    std::string downloadHref_;
};

} // namespace updates
