#pragma once

#include <wx/event.h>
#include <wx/webrequest.h>

#include <functional>
#include <string>

// Обезличенный отчёт об установке: только installation_id, версия и сборка
// плюс подпись HMAC-SHA256 (HCSTAT1|id|version|build) общим секретом приложения.
// Отправляется по HTTPS POST на https://hc.cnclink.ru/api/stats.
namespace statsreport {

class StatsReporter : public wxEvtHandler {
public:
    using Callback = std::function<void(bool ok)>;

    StatsReporter();
    ~StatsReporter() override;

    StatsReporter(const StatsReporter&) = delete;
    StatsReporter& operator=(const StatsReporter&) = delete;

    bool IsBusy() const { return busy_; }
    bool Send(const std::string& installationId,
              const std::string& version,
              int build,
              Callback done);
    const std::string& lastError() const { return last_error_; }

private:
    void onWebState(wxWebRequestEvent& evt);

    wxWebRequest request_;
    Callback callback_;
    bool busy_ = false;
    std::string last_error_;
};

} // namespace statsreport
