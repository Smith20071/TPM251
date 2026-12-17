#pragma once

#include <string>
#include <vector>

// Публичный REST API Яндекс.Диска для чтения публичной папки без токена.
namespace yandexdisk {

struct PublicItem {
    std::string name;
    std::string type;   // "dir" | "file"
    std::string path;
};

struct PublicListing {
    std::string name;
    std::vector<PublicItem> items;
    int total = 0;
    int limit = 0;
    int offset = 0;
};

std::string percentEncode(const std::string& value);

// Приводим ссылку из настроек: обрезаем пробелы по краям.
std::string normalizePublicUrl(const std::string& input);
bool isValidPublicUrl(const std::string& url);

std::string resourcesUrl(const std::string& publicUrl, int limit, int offset);
std::string downloadApiUrl(const std::string& publicUrl, const std::string& path);

// Разбор ответа /public/resources.
bool parseListing(const std::string& jsonText, PublicListing& out,
                  std::string& error);

// Разбор ответа /public/resources/download: поле href.
bool parseDownloadHref(const std::string& jsonText, std::string& href,
                       std::string& error);

// Только для автотестов: подменить адрес cloud-api.yandex.net локальным
// HTTP-сервером. В обычной работе не вызывается.
void setApiBaseForTests(const std::string& base);

} // namespace yandexdisk
