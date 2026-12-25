#pragma once

#include <string>
#include <vector>

// Чистая логика обновлений: версии, разбор update.json, список изменений.
// Здесь нет сети и UI — это удобно для тестов.
namespace updates {

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

// Строгий формат X.Y.Z: только цифры, без ведущих нулей и хвостов.
bool parseVersion(const std::string& text, Version& out);
int  compareVersions(const Version& a, const Version& b);
std::string versionToString(const Version& v);

// Имя подпапки версии на Яндекс.Диске.
bool isVersionFolderName(const std::string& name);

struct Manifest {
    std::string version;
    int         build = 0;             // номер сборки (для локальной папки)
    bool        allowSameVersion = false; // разрешить обновление при равной версии
    std::string exe;
    long long   size = 0;
    std::string sha256;                // нижний регистр
    std::vector<std::string> changes;

    // Необязательный архив ресурсов из той же папки версии.
    struct Package {
        std::string file;
        long long   size = 0;
        std::string sha256;            // нижний регистр
    };

    // Старый формат: help.zip (только справка).
    bool        hasHelp = false;
    Package     help;

    // Новый формат: resources.zip с папками help/, sounds/, seed/.
    bool        hasResources = false;
    Package     resources;
};

// Разбор и проверка update.json. Если expectedVersion не пуст, версия
// манифеста должна с ним совпадать (имя папки).
bool parseManifest(const std::string& jsonText,
                   const std::string& expectedVersion,
                   Manifest& out,
                   std::string& error);

// Сериализация changes для хранения в настройках (JSON-массив строк).
std::string encodeChanges(const std::vector<std::string>& changes);
bool decodeChanges(const std::string& jsonText,
                   std::vector<std::string>& out);

} // namespace updates
