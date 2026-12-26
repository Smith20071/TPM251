#include "services/StatsReporter.h"
#include "utils/HmacSha256.h"

#include <wx/string.h>
#include <wx/utils.h>
#include <nlohmann/json.hpp>

#include <cctype>
#include <string>

namespace statsreport {

namespace {

// 32-байтный общий секрет подписи отчётов (схема HCSTAT1). Тот же секрет
// проверяет stats-сервер (файл hmac.key в его приватном каталоге данных).
// В README/help и отдельными файлами не публикуется.
const unsigned char kReportSecret[32] = {
    0x79, 0xfe, 0x4c, 0xec, 0x43, 0xeb, 0x8d, 0xfb,
    0xc9, 0xa8, 0xe0, 0xba, 0x90, 0xa4, 0xbb, 0x71,
    0x6b, 0x43, 0x2e, 0xe2, 0xad, 0xe0, 0x98, 0x48,
    0xc8, 0x3a, 0x81, 0x3a, 0xb1, 0xd9, 0xcf, 0x05
};

std::string reportSecret() {
    return std::string(reinterpret_cast<const char*>(kReportSecret), sizeof(kReportSecret));
}

// Каноническая строка подписи: HCSTAT1|<installation_id>|<version>|<build>
std::string canonicalReport(const std::string& installationId,
                            const std::string& version,
                            int build) {
    return "HCSTAT1|" + installationId + "|" + version + "|" + std::to_string(build);
}

std::string U8(const char* s) { return wxString(s).utf8_string(); }

std::string endpoint() {
    wxString custom;
    if (wxGetEnv("HEATCONTROL_STATS_URL", &custom) && !custom.empty())
        return custom.utf8_string();
    return "https://hc.cnclink.ru/api/stats";
}

bool validInstallationId(const std::string& id) {
    if (id.size() != 12) return false;
    for (unsigned char c : id)
        if (!std::isdigit(c)) return false;
    return true;
}

} // namespace

StatsReporter::StatsReporter() {
    Bind(wxEVT_WEBREQUEST_STATE, &StatsReporter::onWebState, this);
}

StatsReporter::~StatsReporter() {
    callback_ = nullptr;
    if (request_.IsOk()) {
        request_.Cancel();
        while (request_.IsOk())
            wxYield();
    }
    busy_ = false;
}

bool StatsReporter::Send(const std::string& installationId,
                         const std::string& version,
                         int build,
                         Callback done) {
    if (busy_) {
        last_error_ = U8("Предыдущая отправка статистики ещё выполняется");
        return false;
    }
    if (!validInstallationId(installationId)) {
        last_error_ = U8("Некорректный ID установки");
        return false;
    }
    if (version.empty()) {
        last_error_ = U8("Не указана версия программы");
        return false;
    }

    // Подпись HMAC-SHA256 общим секретом приложения: подтверждает, что отчёт
    // сформирован HeatControl, и защищает installation_id/version/build от подмены.
    const std::string signature = hmacsha256::hmacSha256Hex(
        reportSecret(), canonicalReport(installationId, version, build));
    nlohmann::json body = {
        {"installation_id", installationId},
        {"version", version},
        {"build", build},
        {"signature", signature},
    };
    const std::string text = body.dump();
    last_error_.clear();
    callback_ = std::move(done);
    request_ = wxWebSession::GetDefault().CreateRequest(
        this, wxString::FromUTF8(endpoint()));
    if (!request_.IsOk()) {
        last_error_ = U8("Не удалось создать HTTP-запрос (WinHTTP недоступен)");
        callback_ = nullptr;
        return false;
    }
    request_.SetMethod("POST");
    request_.SetData(wxString::FromUTF8(text), "application/json", wxConvUTF8);
    busy_ = true;
    request_.Start();
    return true;
}

void StatsReporter::onWebState(wxWebRequestEvent& evt) {
    if (!busy_) return;
    const wxWebRequest::State state = evt.GetState();
    if (state == wxWebRequest::State_Active || state == wxWebRequest::State_Idle)
        return;

    bool ok = false;
    if (state == wxWebRequest::State_Completed ||
        state == wxWebRequest::State_Failed) {
        const wxWebResponse response = evt.GetResponse();
        const int status = response.IsOk() ? response.GetStatus() : 0;
        ok = status >= 200 && status < 300;
        if (!ok) {
            if (status > 0)
                last_error_ = wxString::Format("Сервер вернул HTTP %d", status).utf8_string();
            else if (!evt.GetErrorDescription().empty())
                last_error_ = evt.GetErrorDescription().utf8_string();
            else
                last_error_ = U8("Ошибка сети");
        }
    } else if (state == wxWebRequest::State_Cancelled) {
        last_error_ = U8("Отправка отменена");
    } else if (state == wxWebRequest::State_Unauthorized) {
        last_error_ = U8("Сервер отклонил запрос (HTTP 401)");
    } else {
        return;
    }

    busy_ = false;
    request_ = wxWebRequest();
    Callback cb = std::move(callback_);
    callback_ = nullptr;
    if (cb) cb(ok);
}

} // namespace statsreport
