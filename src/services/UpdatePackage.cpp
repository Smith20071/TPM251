#include "services/UpdatePackage.h"
#include "services/UpdateInstaller.h"

#include <wx/ffile.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/string.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <cctype>
#include <memory>
#include <set>
#include <string>

namespace updates {

namespace {

constexpr long long kMaxExtractedBytes = 512LL * 1024 * 1024;

bool isSafeTopLevelName(const wxString& name) {
    if (name.empty() || name.size() > 260) return false;
    if (name == "." || name == "..") return false;
    for (wxUniChar ch : name) {
        const wxUniChar c = ch;
        if (c == '/' || c == '\\' || c == ':' || c < 0x20) return false;
    }
    return name.Find("..") == wxNOT_FOUND;
}

bool readTextFile(const wxString& path, wxString& text) {
    wxFile file;
    if (!file.Open(path, wxFile::read)) return false;
    const bool ok = file.ReadAll(&text, wxConvUTF8);
    file.Close();
    return ok;
}

} // namespace

bool PreparePackageUpdate(const wxString& packageFile,
                          const wxString& targetExe,
                          const Manifest& packageManifest,
                          wxString& stagedExe,
                          wxString& stagedHelpDir,
                          wxString& stagedResourcesDir,
                          Manifest& fullManifest,
                          wxString& error) {
    error.clear();
    fullManifest = Manifest();
    stagedExe.clear();
    stagedHelpDir.clear();
    stagedResourcesDir.clear();

    if (!packageManifest.hasPackage) {
        error = "Манифест не содержит единого пакета обновления";
        return false;
    }

    // Проверяем ещё раз именно здесь: пакет мог быть скопирован из локальной
    // папки или получен из резервного источника.
    if (!VerifyFile(packageFile, packageManifest.package.size,
                    packageManifest.package.sha256, error)) {
        error = "Проверка пакета обновления: " + error;
        return false;
    }

    const wxString unpackDir = UpdateTempDir() + wxFILE_SEP_PATH + "package";
    if (wxFileName::DirExists(unpackDir))
        wxFileName::Rmdir(unpackDir, wxPATH_RMDIR_RECURSIVE);
    if (!wxFileName::DirExists(UpdateTempDir()) &&
        !wxFileName::Mkdir(UpdateTempDir(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не удалось создать временную папку обновления";
        return false;
    }
    if (!wxFileName::Mkdir(unpackDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не удалось создать папку для распаковки пакета";
        return false;
    }

    auto cleanupUnpack = [&unpackDir]() {
        if (wxFileName::DirExists(unpackDir))
            wxFileName::Rmdir(unpackDir, wxPATH_RMDIR_RECURSIVE);
    };

    wxFFileInputStream in(packageFile);
    if (!in.IsOk()) {
        cleanupUnpack();
        error = "Не удалось открыть пакет обновления";
        return false;
    }

    wxZipInputStream zip(in);
    std::set<std::string> seen;
    long long extractedBytes = 0;
    int extractedFiles = 0;

    while (true) {
        std::unique_ptr<wxZipEntry> entry(zip.GetNextEntry());
        if (!entry) break;
        if (entry->IsDir()) continue;

        const wxString name = entry->GetName();
        if (!isSafeTopLevelName(name)) {
            cleanupUnpack();
            error = "Недопустимое имя файла в пакете обновления: " + name;
            return false;
        }
        const std::string key = name.Lower().utf8_string();
        if (!seen.insert(key).second) {
            cleanupUnpack();
            error = "Повторяющийся файл в пакете обновления: " + name;
            return false;
        }

        const wxFileOffset declared = entry->GetSize();
        if (declared > kMaxExtractedBytes || extractedBytes > kMaxExtractedBytes - declared) {
            cleanupUnpack();
            error = "Слишком большой объём данных в пакете обновления";
            return false;
        }

        const wxString outPath = unpackDir + wxFILE_SEP_PATH + name;
        wxFFile out(outPath, "wb");
        if (!out.IsOpened()) {
            cleanupUnpack();
            error = "Не удалось записать файл пакета: " + name;
            return false;
        }

        char buf[16384];
        while (true) {
            zip.Read(buf, sizeof(buf));
            const size_t n = zip.LastRead();
            if (n == 0) break;
            if (out.Write(buf, n) != n) {
                out.Close();
                cleanupUnpack();
                error = "Ошибка записи файла пакета: " + name;
                return false;
            }
            extractedBytes += static_cast<long long>(n);
            if (extractedBytes > kMaxExtractedBytes) {
                out.Close();
                cleanupUnpack();
                error = "Слишком большой объём данных в пакете обновления";
                return false;
            }
        }
        out.Close();
        ++extractedFiles;
    }

    if (extractedFiles == 0) {
        cleanupUnpack();
        error = "Пакет обновления пуст";
        return false;
    }

    wxString manifestText;
    const wxString innerManifestPath = unpackDir + wxFILE_SEP_PATH + "update.json";
    if (!wxFileExists(innerManifestPath) || !readTextFile(innerManifestPath, manifestText)) {
        cleanupUnpack();
        error = "В пакете обновления нет update.json";
        return false;
    }

    Manifest inner;
    std::string parseError;
    if (!parseManifest(manifestText.utf8_string(), packageManifest.version,
                       inner, parseError)) {
        cleanupUnpack();
        error = "Внутренний манифест пакета: " + wxString::FromUTF8(parseError);
        return false;
    }
    if (inner.hasPackage || inner.exe.empty()) {
        cleanupUnpack();
        error = "Внутренний манифест пакета должен быть полным (exe/help/resources)";
        return false;
    }
    if (inner.build != packageManifest.build) {
        cleanupUnpack();
        error = "Номер сборки внутри пакета не совпадает с манифестом обновления";
        return false;
    }

    const wxString exePath = unpackDir + wxFILE_SEP_PATH + wxString::FromUTF8(inner.exe);
    if (!wxFileExists(exePath)) {
        cleanupUnpack();
        error = "В пакете обновления нет " + wxString::FromUTF8(inner.exe);
        return false;
    }
    if (!StageUpdate(exePath, targetExe, inner, stagedExe, error)) {
        cleanupUnpack();
        error = "Подготовка программы из пакета: " + error;
        return false;
    }

    if (inner.hasResources) {
        const wxString resPath = unpackDir + wxFILE_SEP_PATH +
                                 wxString::FromUTF8(inner.resources.file);
        if (!wxFileExists(resPath)) {
            cleanupUnpack();
            error = "В пакете обновления нет " + wxString::FromUTF8(inner.resources.file);
            return false;
        }
        if (!StageResources(resPath, targetExe, inner, stagedResourcesDir, error)) {
            cleanupUnpack();
            error = "Подготовка ресурсов из пакета: " + error;
            return false;
        }
    } else if (inner.hasHelp) {
        const wxString helpPath = unpackDir + wxFILE_SEP_PATH +
                                  wxString::FromUTF8(inner.help.file);
        if (!wxFileExists(helpPath)) {
            cleanupUnpack();
            error = "В пакете обновления нет " + wxString::FromUTF8(inner.help.file);
            return false;
        }
        if (!StageHelp(helpPath, targetExe, inner, stagedHelpDir, error)) {
            cleanupUnpack();
            error = "Подготовка справки из пакета: " + error;
            return false;
        }
    }

    cleanupUnpack();
    fullManifest = inner;
    return true;
}

} // namespace updates
