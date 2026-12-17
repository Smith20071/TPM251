#include "services/YandexDisk.h"

#include <wx/string.h>
#include <nlohmann/json.hpp>

#include <cctype>

namespace yandexdisk {

namespace {

std::string U8(const wxString& s) { return s.utf8_string(); }

std::string& apiBaseOverride() {
    static std::string base;
    return base;
}

std::string apiBase() {
    const std::string& base = apiBaseOverride();
    return base.empty() ? std::string("https://cloud-api.yandex.net") : base;
}

} // namespace

void setApiBaseForTests(const std::string& base) {
    std::string b = base;
    while (!b.empty() && b.back() == '/') b.pop_back();
    apiBaseOverride() = b;
}

std::string percentEncode(const std::string& value) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string normalizePublicUrl(const std::string& input) {
    size_t a = 0, b = input.size();
    while (a < b && std::isspace(static_cast<unsigned char>(input[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(input[b - 1]))) --b;
    std::string s = input.substr(a, b - a);
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

bool isValidPublicUrl(const std::string& url) {
    if (url.empty() || url.size() > 2048) return false;
    const bool https = url.compare(0, 8, "https://") == 0;
    const bool http  = url.compare(0, 7, "http://") == 0;
    if (!https && !http) return false;
    const size_t schemeLen = https ? 8 : 7;
    return url.find('.', schemeLen) != std::string::npos &&
           url.find(' ', schemeLen) == std::string::npos;
}

std::string resourcesUrl(const std::string& publicUrl, int limit, int offset) {
    return apiBase() + "/v1/disk/public/resources?public_key=" +
           percentEncode(publicUrl) +
           "&limit=" + std::to_string(limit) +
           "&offset=" + std::to_string(offset);
}

std::string downloadApiUrl(const std::string& publicUrl, const std::string& path) {
    return apiBase() + "/v1/disk/public/resources/download?public_key=" +
           percentEncode(publicUrl) + "&path=" + percentEncode(path);
}

bool parseListing(const std::string& jsonText, PublicListing& out,
                  std::string& error) {
    out = PublicListing();
    error.clear();
    try {
        const nlohmann::json j = nlohmann::json::parse(jsonText);
        if (!j.is_object()) {
            error = U8("Ответ сервера: ожидался JSON-объект");
            return false;
        }
        if (j.contains("name") && j["name"].is_string())
            out.name = j["name"].get<std::string>();
        if (!j.contains("_embedded") || !j["_embedded"].is_object() ||
            !j["_embedded"].contains("items") || !j["_embedded"]["items"].is_array()) {
            error = U8("Ответ сервера: нет списка файлов папки");
            return false;
        }
        const auto& emb = j["_embedded"];
        if (emb.contains("total") && emb["total"].is_number_integer())
            out.total = emb["total"].get<int>();
        if (emb.contains("limit") && emb["limit"].is_number_integer())
            out.limit = emb["limit"].get<int>();
        if (emb.contains("offset") && emb["offset"].is_number_integer())
            out.offset = emb["offset"].get<int>();

        for (const auto& it : emb["items"]) {
            if (!it.is_object()) continue;
            PublicItem item;
            if (it.contains("name") && it["name"].is_string())
                item.name = it["name"].get<std::string>();
            if (it.contains("type") && it["type"].is_string())
                item.type = it["type"].get<std::string>();
            if (it.contains("path") && it["path"].is_string())
                item.path = it["path"].get<std::string>();
            if (!item.name.empty()) out.items.push_back(std::move(item));
        }
        if (out.total == 0 && !out.items.empty())
            out.total = static_cast<int>(out.items.size());
        return true;
    } catch (const std::exception& e) {
        error = U8("Ответ сервера: некорректный JSON (") + e.what() + ")";
        return false;
    }
}

bool parseDownloadHref(const std::string& jsonText, std::string& href,
                       std::string& error) {
    href.clear();
    error.clear();
    try {
        const nlohmann::json j = nlohmann::json::parse(jsonText);
        if (!j.is_object() || !j.contains("href") || !j["href"].is_string()) {
            error = U8("Ответ сервера: не получена ссылка на скачивание");
            return false;
        }
        href = j["href"].get<std::string>();
        if (href.compare(0, 8, "https://") != 0 && href.compare(0, 7, "http://") != 0) {
            href.clear();
            error = U8("Ответ сервера: неверная ссылка на скачивание");
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        error = U8("Ответ сервера: некорректный JSON (") + e.what() + ")";
        return false;
    }
}

} // namespace yandexdisk
