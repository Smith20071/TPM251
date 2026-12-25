#include "services/UpdateInfo.h"

#include <wx/string.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <climits>

namespace updates {

namespace {

std::string U8(const char* s) { return wxString(s).utf8_string(); }

std::string trimCopy(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool isHex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (unsigned char c : s)
        if (!std::isxdigit(c)) return false;
    return true;
}

bool isSimpleFileName(const std::string& name, const char* requiredExt) {
    if (name.empty() || name.size() > 260) return false;
    if (name == "." || name == "..") return false;
    for (unsigned char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c < 0x20) return false;
    }
    if (name.find("..") != std::string::npos) return false;
    const size_t extLen = std::char_traits<char>::length(requiredExt);
    if (name.size() < extLen) return false;
    std::string tail = name.substr(name.size() - extLen);
    std::transform(tail.begin(), tail.end(), tail.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return tail == requiredExt;
}

bool isSimpleExeName(const std::string& name) {
    return isSimpleFileName(name, ".exe");
}

bool isSimpleZipName(const std::string& name) {
    return isSimpleFileName(name, ".zip");
}

bool parsePackageField(const nlohmann::json& j, const char* key,
                       updates::Manifest::Package& out, std::string& error) {
    if (!j.contains(key) || j[key].is_null()) return true;   // необязательное поле
    const auto& h = j[key];
    const std::string name(key);
    if (!h.is_object()) {
        error = U8("update.json: поле ") + name + U8(" должно быть объектом");
        return false;
    }
    if (!h.contains("file") || !h["file"].is_string() ||
        !isSimpleZipName(h["file"].get<std::string>())) {
        error = U8("update.json: неверное имя файла в поле ") + name;
        return false;
    }
    if (!h.contains("size") ||
        (!h["size"].is_number_integer() && !h["size"].is_number_unsigned())) {
        error = U8("update.json: не указан размер файла в поле ") + name;
        return false;
    }
    const long long size = h["size"].get<long long>();
    if (size <= 0 || size > 256LL * 1024 * 1024) {
        error = U8("update.json: недопустимый размер файла в поле ") + name;
        return false;
    }
    if (!h.contains("sha256") || !h["sha256"].is_string() ||
        !isHex64(h["sha256"].get<std::string>())) {
        error = U8("update.json: неверная контрольная сумма файла в поле ") + name;
        return false;
    }
    std::string sha = h["sha256"].get<std::string>();
    std::transform(sha.begin(), sha.end(), sha.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    out.file = h["file"].get<std::string>();
    out.size = size;
    out.sha256 = sha;
    return true;
}

} // namespace

bool parseVersion(const std::string& text, Version& out) {
    Version v;
    size_t i = 0;
    int* parts[3] = { &v.major, &v.minor, &v.patch };
    for (int n = 0; n < 3; ++n) {
        if (i >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i])))
            return false;
        long long value = 0;
        while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
            value = value * 10 + (text[i] - '0');
            if (value > 1000000) return false;
            ++i;
        }
        *parts[n] = static_cast<int>(value);
        if (n < 2) {
            if (i >= text.size() || text[i] != '.') return false;
            ++i;
        }
    }
    if (i != text.size()) return false;
    // Каноническая запись: без ведущих нулей в компонентах.
    if (versionToString(v) != text) return false;
    out = v;
    return true;
}

int compareVersions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return 0;
}

std::string versionToString(const Version& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." +
           std::to_string(v.patch);
}

bool isVersionFolderName(const std::string& name) {
    Version v;
    return parseVersion(name, v);
}

bool parseManifest(const std::string& jsonText,
                   const std::string& expectedVersion,
                   Manifest& out,
                   std::string& error) {
    out = Manifest();
    error.clear();

    nlohmann::json j;
    try {
        j = nlohmann::json::parse(jsonText);
    } catch (const std::exception& e) {
        error = U8("update.json: некорректный JSON (") + e.what() + ")";
        return false;
    }

    if (!j.is_object()) {
        error = U8("update.json: ожидался JSON-объект");
        return false;
    }

    try {
        if (!j.contains("version") || !j["version"].is_string()) {
            error = U8("update.json: не указана версия");
            return false;
        }
        Version parsed;
        const std::string version = j["version"].get<std::string>();
        if (!parseVersion(version, parsed)) {
            error = U8("update.json: неверный формат версии (нужно X.Y.Z)");
            return false;
        }
        if (!expectedVersion.empty() && version != expectedVersion) {
            error = U8("update.json: версия не совпадает с именем папки");
            return false;
        }

        if (!j.contains("exe") || !j["exe"].is_string() ||
            !isSimpleExeName(j["exe"].get<std::string>())) {
            error = U8("update.json: неверное имя exe");
            return false;
        }

        if (!j.contains("size") ||
            (!j["size"].is_number_integer() && !j["size"].is_number_unsigned())) {
            error = U8("update.json: не указан размер файла");
            return false;
        }
        const long long size = j["size"].get<long long>();
        if (size <= 0 || size > 512LL * 1024 * 1024) {
            error = U8("update.json: недопустимый размер файла");
            return false;
        }

        if (!j.contains("sha256") || !j["sha256"].is_string() ||
            !isHex64(j["sha256"].get<std::string>())) {
            error = U8("update.json: неверная контрольная сумма SHA-256");
            return false;
        }
        std::string sha = j["sha256"].get<std::string>();
        std::transform(sha.begin(), sha.end(), sha.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (!j.contains("changes") || !j["changes"].is_array() ||
            j["changes"].empty()) {
            error = U8("update.json: не указан список изменений");
            return false;
        }
        std::vector<std::string> changes;
        for (const auto& item : j["changes"]) {
            if (!item.is_string()) {
                error = U8("update.json: список изменений должен состоять из строк");
                return false;
            }
            std::string text = item.get<std::string>();
            if (trimCopy(text).empty() || text.size() > 4000) {
                error = U8("update.json: пустая или слишком длинная строка изменений");
                return false;
            }
            changes.push_back(text);
        }
        if (changes.size() > 100) {
            error = U8("update.json: слишком много пунктов изменений");
            return false;
        }

        Manifest::Package help;
        if (!parsePackageField(j, "help", help, error)) return false;
        Manifest::Package resources;
        if (!parsePackageField(j, "resources", resources, error)) return false;
        const bool hasHelp = j.contains("help") && !j["help"].is_null();
        const bool hasResources = j.contains("resources") && !j["resources"].is_null();

        out.version = version;
        if (j.contains("build") && j["build"].is_number_integer())
            out.build = j["build"].get<int>();
        if (out.build < 0) out.build = 0;
        if (j.contains("allow_same_version") && j["allow_same_version"].is_boolean())
            out.allowSameVersion = j["allow_same_version"].get<bool>();
        out.exe = j["exe"].get<std::string>();
        out.size = size;
        out.sha256 = sha;
        out.changes = std::move(changes);
        out.hasHelp = hasHelp;
        out.help = help;
        out.hasResources = hasResources;
        out.resources = resources;
        return true;
    } catch (const std::exception& e) {
        error = U8("update.json: ошибка разбора (") + e.what() + ")";
        return false;
    }
}

std::string encodeChanges(const std::vector<std::string>& changes) {
    return nlohmann::json(changes).dump();
}

bool decodeChanges(const std::string& jsonText, std::vector<std::string>& out) {
    out.clear();
    if (jsonText.empty()) return true;
    try {
        const nlohmann::json j = nlohmann::json::parse(jsonText);
        if (!j.is_array()) return false;
        for (const auto& item : j) {
            if (!item.is_string()) return false;
            out.push_back(item.get<std::string>());
        }
        return true;
    } catch (const std::exception&) {
        out.clear();
        return false;
    }
}

} // namespace updates
