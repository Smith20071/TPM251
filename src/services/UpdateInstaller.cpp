#include "services/UpdateInstaller.h"

#include "utils/Sha256.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/utils.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <string>
#include <vector>

namespace updates {

namespace {

wxString winErrorText(DWORD code) {
    wchar_t* buf = nullptr;
    const DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    wxString text;
    if (n && buf) text = wxString(buf, n);
    if (buf) LocalFree(buf);
    text.Trim(true);
    text.Trim(false);
    if (text.empty())
        text = wxString::Format("код ошибки %lu", static_cast<unsigned long>(code));
    return text;
}

wxString withWinError(const wxString& prefix, DWORD code) {
    return prefix + ": " + winErrorText(code);
}

void showHelperError(const wxString& message) {
    wxMessageBox(message, "HeatControl - обновление",
                 wxOK | wxICON_ERROR | wxSTAY_ON_TOP);
}

std::vector<wxString> commandLineArgs() {
    std::vector<wxString> out;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return out;
    for (int i = 0; i < argc; ++i) out.push_back(wxString(argv[i]));
    LocalFree(argv);
    return out;
}

bool moveWithRetry(const wxString& from, const wxString& to, int attempts = 40) {
    for (int i = 0; i < attempts; ++i) {
        if (MoveFileExW(from.wc_str(), to.wc_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        const DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED &&
            e != ERROR_LOCK_VIOLATION)
            break;
        ::Sleep(250);
    }
    return false;
}

bool copyWithRetry(const wxString& from, const wxString& to, int attempts = 10) {
    for (int i = 0; i < attempts; ++i) {
        if (CopyFileW(from.wc_str(), to.wc_str(), FALSE)) return true;
        const DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED &&
            e != ERROR_LOCK_VIOLATION)
            break;
        ::Sleep(200);
    }
    return false;
}

bool removeDirRetry(const wxString& dir, int attempts = 25) {
    if (!wxFileName::DirExists(dir)) return true;
    for (int i = 0; i < attempts; ++i) {
        if (wxFileName::Rmdir(dir, wxPATH_RMDIR_RECURSIVE)) return true;
        if (!wxFileName::DirExists(dir)) return true;
        ::Sleep(200);
    }
    return !wxFileName::DirExists(dir);
}

// Проверка пути внутри help.zip: только относительные пути без «..»,
// абсолютных путей, дисков и двоеточий.
bool safeZipEntryPath(const wxString& raw, wxString& out) {
    out = raw;
    out.Replace("\\", "/");
    if (out.empty() || out.StartsWith("/") || out.Find(':') != wxNOT_FOUND)
        return false;
    const size_t npos = static_cast<size_t>(-1);
    size_t start = 0;
    bool any = false;
    while (start <= out.size()) {
        const size_t slash = out.find('/', start);
        const wxString part = out.Mid(start, slash == npos ? npos : slash - start);
        if (part.empty() || part == "." || part == "..") return false;
        any = true;
        if (slash == npos) break;
        start = slash + 1;
    }
    return any;
}

bool launchExe(const wxString& exe, wxString& error) {
    std::wstring exeW = exe.ToStdWstring();
    std::wstring dirW = wxFileName(exe).GetPath().ToStdWstring();
    std::wstring cmdW = L"\"" + exeW + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exeW.c_str(), &cmdW[0], nullptr, nullptr, FALSE, 0,
                        nullptr, dirW.empty() ? nullptr : dirW.c_str(),
                        &si, &pi)) {
        error = withWinError("Не удалось запустить программу", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool waitForParent(unsigned long pid, wxString& error) {
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                           FALSE, pid);
    if (!h) {
        const DWORD e = GetLastError();
        if (e == ERROR_INVALID_PARAMETER) return true;   // уже завершился
        error = withWinError("Не удалось открыть процесс основной программы", e);
        return false;
    }
    const DWORD wr = WaitForSingleObject(h, 90000);
    CloseHandle(h);
    if (wr == WAIT_TIMEOUT) {
        error = "Основная программа не завершилась за 90 секунд. "
                "Обновление отменено, файлы не изменены.";
        return false;
    }
    if (wr != WAIT_OBJECT_0) {
        error = withWinError("Ошибка ожидания завершения программы", GetLastError());
        return false;
    }
    return true;
}

} // namespace

bool IsUpdaterHelperMode() {
    const std::vector<wxString> args = commandLineArgs();
    return args.size() >= 2 && args[1] == "--apply-update";
}

wxString CurrentExePath() {
    std::vector<wchar_t> buf(32768);
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(),
                                       static_cast<DWORD>(buf.size()));
    if (n == 0 || n >= buf.size()) return wxString();
    return wxString(buf.data(), n);
}

wxString UpdateTempDir() {
    return wxFileName::GetTempDir() + wxFILE_SEP_PATH + "HeatControlUpdate";
}

void CleanupUpdateTemp() {
    const wxString dir = UpdateTempDir();
    if (!wxFileName::DirExists(dir)) return;
    // Может не удаться сразу: helper ещё завершается. Тогда почистим
    // при следующем запуске. Папка data/ сюда не входит.
    wxFileName::Rmdir(dir, wxPATH_RMDIR_RECURSIVE);
}

bool VerifyFile(const wxString& path,
                long long expectedSize,
                const std::string& expectedSha256,
                wxString& error) {
    error.clear();
    wxFile file;
    if (!file.Open(path, wxFile::read)) {
        error = "Не удалось открыть файл: " + path;
        return false;
    }
    const wxFileOffset len = file.Length();
    if (len < 0) {
        error = "Не удалось определить размер файла: " + path;
        return false;
    }
    if (static_cast<long long>(len) != expectedSize) {
        error = wxString::Format(
            "Размер файла не совпадает с ожидаемым (получено %lld, ожидалось %lld байт)",
            static_cast<long long>(len), expectedSize);
        return false;
    }
    std::string data;
    data.resize(static_cast<size_t>(len));
    if (len > 0) {
        const ssize_t got = file.Read(&data[0], static_cast<size_t>(len));
        if (got != static_cast<ssize_t>(len)) {
            error = "Не удалось прочитать файл целиком: " + path;
            return false;
        }
    }
    const std::string actual = sha256::hash(data);
    if (actual != expectedSha256) {
        error = "Контрольная сумма SHA-256 не совпадает";
        return false;
    }
    return true;
}

bool StageUpdate(const wxString& downloadedFile,
                 const wxString& targetExe,
                 const Manifest& manifest,
                 wxString& stagedExe,
                 wxString& error) {
    error.clear();
    stagedExe.clear();

    if (!wxFileExists(targetExe)) {
        error = "Не найден установленный файл программы: " + targetExe;
        return false;
    }
    if (!VerifyFile(downloadedFile, manifest.size, manifest.sha256, error)) {
        error = "Проверка скачанного файла: " + error;
        return false;
    }

    const wxString staged = targetExe + ".new";
    if (!copyWithRetry(downloadedFile, staged)) {
        error = withWinError(
            "Не удалось записать новую версию в папку программы", GetLastError());
        return false;
    }
    if (!VerifyFile(staged, manifest.size, manifest.sha256, error)) {
        DeleteFileW(staged.wc_str());
        error = "Проверка подготовленного файла: " + error;
        return false;
    }
    stagedExe = staged;
    return true;
}

bool StageHelp(const wxString& helpZip,
               const wxString& targetExe,
               const Manifest& manifest,
               wxString& stagedHelpDir,
               wxString& error) {
    error.clear();
    stagedHelpDir.clear();

    if (!manifest.hasHelp) {
        error = "В описании обновления нет архива справки";
        return false;
    }
    if (!VerifyFile(helpZip, manifest.help.size, manifest.help.sha256, error)) {
        error = "Проверка help.zip: " + error;
        return false;
    }

    const wxString dataDir = wxFileName(targetExe).GetPath() +
                             wxFILE_SEP_PATH + "data";
    if (!wxFileName::DirExists(dataDir) &&
        !wxFileName::Mkdir(dataDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не найдена или не создана папка data рядом с программой";
        return false;
    }
    const wxString staged = dataDir + wxFILE_SEP_PATH + "help.new";
    if (wxFileName::DirExists(staged) && !removeDirRetry(staged)) {
        error = "Не удалось очистить старую подготовительную папку справки";
        return false;
    }
    if (!wxFileName::Mkdir(staged, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не удалось создать папку data/help.new";
        return false;
    }

    auto fail = [&](const wxString& text) {
        error = text;
        removeDirRetry(staged);
        return false;
    };

    wxFFileInputStream input(helpZip);
    if (!input.IsOk())
        return fail("Не удалось открыть help.zip");
    wxZipInputStream zip(input);

    int files = 0;
    unsigned long long total = 0;
    while (true) {
        std::unique_ptr<wxZipEntry> entry(zip.GetNextEntry());
        if (!entry) break;
        if (entry->IsDir()) continue;

        wxString rel;
        if (!safeZipEntryPath(entry->GetName(), rel))
            return fail("Архив справки содержит недопустимый путь: " +
                        entry->GetName());

        wxString dest = staged + wxFILE_SEP_PATH + rel;
        dest.Replace("/", wxFILE_SEP_PATH);
        const wxString parent = wxFileName(dest).GetPath();
        if (!parent.empty() && !wxFileName::DirExists(parent) &&
            !wxFileName::Mkdir(parent, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL))
            return fail("Не удалось создать папку для файла справки: " + rel);

        wxFFile out(dest, "wb");
        if (!out.IsOpened())
            return fail("Не удалось записать файл справки: " + rel);

        char buf[8192];
        unsigned long long written = 0;
        while (true) {
            const size_t n = zip.Read(buf, sizeof(buf)).LastRead();
            if (n == 0) break;
            written += n;
            total += n;
            if (written > 64ULL * 1024 * 1024 ||
                total > 256ULL * 1024 * 1024) {
                out.Close();
                return fail("Архив справки слишком большой");
            }
            if (out.Write(buf, n) != n) {
                out.Close();
                return fail("Ошибка записи файла справки: " + rel);
            }
        }
        out.Close();
        ++files;
    }

    if (files == 0 ||
        !wxFileExists(staged + wxFILE_SEP_PATH + "index.html"))
        return fail("В архиве справки нет index.html");

    stagedHelpDir = staged;
    return true;
}

bool StageResources(const wxString& resourcesZip,
                    const wxString& targetExe,
                    const Manifest& manifest,
                    wxString& stagedResourcesDir,
                    wxString& error) {
    error.clear();
    stagedResourcesDir.clear();

    if (!manifest.hasResources) {
        error = "В описании обновления нет архива ресурсов";
        return false;
    }
    if (!VerifyFile(resourcesZip, manifest.resources.size,
                    manifest.resources.sha256, error)) {
        error = "Проверка resources.zip: " + error;
        return false;
    }

    const wxString dataDir = wxFileName(targetExe).GetPath() +
                             wxFILE_SEP_PATH + "data";
    if (!wxFileName::DirExists(dataDir) &&
        !wxFileName::Mkdir(dataDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не найдена или не создана папка data рядом с программой";
        return false;
    }
    const wxString staged = dataDir + wxFILE_SEP_PATH + "resources.new";
    if (wxFileName::DirExists(staged) && !removeDirRetry(staged)) {
        error = "Не удалось очистить старую подготовительную папку ресурсов";
        return false;
    }
    if (!wxFileName::Mkdir(staged, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не удалось создать папку data/resources.new";
        return false;
    }

    auto fail = [&](const wxString& text) {
        error = text;
        removeDirRetry(staged);
        return false;
    };

    wxFFileInputStream input(resourcesZip);
    if (!input.IsOk())
        return fail("Не удалось открыть resources.zip");
    wxZipInputStream zip(input);

    int files = 0;
    unsigned long long total = 0;
    while (true) {
        std::unique_ptr<wxZipEntry> entry(zip.GetNextEntry());
        if (!entry) break;
        if (entry->IsDir()) continue;

        wxString rel;
        if (!safeZipEntryPath(entry->GetName(), rel))
            return fail("Архив ресурсов содержит недопустимый путь: " +
                        entry->GetName());
        const wxString top = rel.BeforeFirst('/');
        if (top != "help" && top != "sounds" && top != "seed")
            return fail("Архив ресурсов содержит недопустимую папку: " + top);

        wxString dest = staged + wxFILE_SEP_PATH + rel;
        dest.Replace("/", wxFILE_SEP_PATH);
        const wxString parent = wxFileName(dest).GetPath();
        if (!parent.empty() && !wxFileName::DirExists(parent) &&
            !wxFileName::Mkdir(parent, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL))
            return fail("Не удалось создать папку для файла ресурсов: " + rel);

        wxFFile out(dest, "wb");
        if (!out.IsOpened())
            return fail("Не удалось записать файл ресурсов: " + rel);

        char buf[8192];
        unsigned long long written = 0;
        while (true) {
            const size_t n = zip.Read(buf, sizeof(buf)).LastRead();
            if (n == 0) break;
            written += n;
            total += n;
            if (written > 64ULL * 1024 * 1024 ||
                total > 256ULL * 1024 * 1024) {
                out.Close();
                return fail("Архив ресурсов слишком большой");
            }
            if (out.Write(buf, n) != n) {
                out.Close();
                return fail("Ошибка записи файла ресурсов: " + rel);
            }
        }
        out.Close();
        ++files;
    }

    if (files == 0)
        return fail("Архив ресурсов пуст");
    const wxString required[] = {
        "help\\index.html",
        "sounds\\finish.wav",
        "sounds\\error.wav",
        "seed\\materials.csv",
        "seed\\modes.csv",
        "seed\\cooling.csv",
        "seed\\templates.csv",
        "seed\\template_steps.csv",
        "seed\\cards.csv",
        "seed\\points.csv",
        "seed\\zones.csv"
    };
    for (const wxString& rel : required) {
        if (!wxFileExists(staged + wxFILE_SEP_PATH + rel))
            return fail("В архиве ресурсов нет файла " + rel);
    }

    stagedResourcesDir = staged;
    return true;
}

bool StartUpdaterHelper(const wxString& targetExe,
                        const wxString& stagedExe,
                        unsigned long parentPid,
                        wxString& error,
                        const wxString& stagedHelpDir,
                        const wxString& stagedResourcesDir) {
    error.clear();
    const wxString current = CurrentExePath();
    if (current.empty() || !wxFileExists(current)) {
        error = "Не удалось определить путь к текущей программе";
        return false;
    }
    if (!wxFileExists(stagedExe)) {
        error = "Не найден подготовленный файл обновления";
        return false;
    }
    if (!stagedHelpDir.empty() &&
        (!wxFileName::DirExists(stagedHelpDir) ||
         !wxFileExists(stagedHelpDir + wxFILE_SEP_PATH + "index.html"))) {
        error = "Не найдена подготовленная справка (data/help.new)";
        return false;
    }
    if (!stagedHelpDir.empty() && !stagedResourcesDir.empty()) {
        error = "Переданы одновременно старая и новая подготовка ресурсов";
        return false;
    }
    if (!stagedResourcesDir.empty()) {
        const wxString dirs[] = { "help", "sounds", "seed" };
        for (const wxString& name : dirs) {
            if (!wxFileName::DirExists(stagedResourcesDir + wxFILE_SEP_PATH + name)) {
                error = "Не найдена подготовленная папка ресурсов data/resources.new/" + name;
                return false;
            }
        }
        if (!wxFileExists(stagedResourcesDir + wxFILE_SEP_PATH + "help\\index.html")) {
            error = "В подготовленной справке нет index.html";
            return false;
        }
    }

    const wxString tempDir = UpdateTempDir();
    if (!wxFileName::DirExists(tempDir) &&
        !wxFileName::Mkdir(tempDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Не удалось создать временную папку обновления";
        return false;
    }

    const wxString helperPath = tempDir + wxFILE_SEP_PATH +
        wxString::Format("HeatControlUpdater_%lu_%llu.exe",
                         parentPid,
                         static_cast<unsigned long long>(GetTickCount64()));
    if (!copyWithRetry(current, helperPath)) {
        error = withWinError("Не удалось подготовить помощник обновления",
                             GetLastError());
        return false;
    }

    std::wstring cmd = L"\"" + helperPath.ToStdWstring() + L"\" --apply-update " +
        std::to_wstring(parentPid) + L" \"" + targetExe.ToStdWstring() + L"\" \"" +
        stagedExe.ToStdWstring() + L"\"";
    if (!stagedHelpDir.empty())
        cmd += L" \"" + stagedHelpDir.ToStdWstring() + L"\"";
    if (!stagedResourcesDir.empty()) {
        if (stagedHelpDir.empty()) cmd += L" \"\"";
        cmd += L" \"" + stagedResourcesDir.ToStdWstring() + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(helperPath.wc_str(), &cmd[0], nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &si, &pi)) {
        error = withWinError("Не удалось запустить помощник обновления",
                             GetLastError());
        DeleteFileW(helperPath.wc_str());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

int RunUpdaterHelper() {
    const std::vector<wxString> args = commandLineArgs();
    if (args.size() < 5 || args[1] != "--apply-update") {
        showHelperError("Помощник обновления запущен с неверными параметрами.");
        return 2;
    }

    wchar_t* end = nullptr;
    const unsigned long pid = wcstoul(args[2].wc_str(), &end, 10);
    if (pid == 0 || !end || *end != L'\0') {
        showHelperError("Помощник обновления: неверный идентификатор процесса.");
        return 2;
    }
    const wxString targetExe = args[3];
    const wxString stagedExe = args[4];
    const wxString backupExe = targetExe + ".old";

    if (!wxFileExists(targetExe) || !wxFileExists(stagedExe)) {
        showHelperError("Помощник обновления: не найден файл программы "
                        "или подготовленный файл обновления.");
        return 3;
    }

    wxString error;
    if (!waitForParent(pid, error)) {
        showHelperError(error);
        return 3;
    }

    // Шестой аргумент — старая подготовка help.new (0.4.2/0.4.3),
    // седьмой — resources.new с подпапками help/, sounds/, seed/.
    const wxString stagedHelp = args.size() >= 6 ? args[5] : wxString();
    const wxString stagedResources = args.size() >= 7 ? args[6] : wxString();
    const wxString dataDir = wxFileName(targetExe).GetPath() +
                             wxFILE_SEP_PATH + "data";

    struct DirSwap {
        wxString name;
        wxString staged;
        wxString target;
        wxString backup;
        bool backedUp = false;
        bool installed = false;
    };
    std::vector<DirSwap> swaps;
    if (!stagedResources.empty()) {
        const wxString names[] = { "help", "sounds", "seed" };
        for (const wxString& name : names) {
            DirSwap s;
            s.name = name;
            s.staged = stagedResources + wxFILE_SEP_PATH + name;
            s.target = dataDir + wxFILE_SEP_PATH + name;
            s.backup = s.target + ".old";
            swaps.push_back(s);
        }
    } else if (!stagedHelp.empty()) {
        DirSwap s;
        s.name = "help";
        s.staged = stagedHelp;
        s.target = dataDir + wxFILE_SEP_PATH + "help";
        s.backup = s.target + ".old";
        swaps.push_back(s);
    }

    auto launchOld = [&]() {
        wxString ignored;
        launchExe(targetExe, ignored);
    };
    auto rollbackResources = [&]() -> bool {
        bool ok = true;
        for (auto it = swaps.rbegin(); it != swaps.rend(); ++it) {
            if (it->installed && !removeDirRetry(it->target)) ok = false;
            if (it->backedUp && !moveWithRetry(it->backup, it->target))
                ok = false;
            if (wxFileName::DirExists(it->staged) &&
                !removeDirRetry(it->staged))
                ok = false;
        }
        if (!stagedResources.empty() &&
            wxFileName::DirExists(stagedResources) &&
            !removeDirRetry(stagedResources))
            ok = false;
        return ok;
    };

    if (!swaps.empty()) {
        if (!wxFileName::DirExists(dataDir)) {
            showHelperError("Помощник обновления: не найдена папка data рядом с программой.");
            launchOld();
            return 3;
        }
        for (const DirSwap& s : swaps) {
            if (!wxFileName::DirExists(s.staged)) {
                showHelperError("Помощник обновления: не найдена подготовленная папка data/" +
                                s.name + ".new.");
                launchOld();
                return 3;
            }
            if (s.name == "help" &&
                !wxFileExists(s.staged + wxFILE_SEP_PATH + "index.html")) {
                showHelperError("Помощник обновления: в подготовленной справке нет index.html.");
                launchOld();
                return 3;
            }
        }
    }

    for (DirSwap& s : swaps) {
        if (wxFileName::DirExists(s.backup) && !removeDirRetry(s.backup)) {
            showHelperError("Не удалось очистить старую резервную копию " +
                            s.backup);
            launchOld();
            return 4;
        }
        if (wxFileName::DirExists(s.target)) {
            if (!moveWithRetry(s.target, s.backup)) {
                error = withWinError("Не удалось сохранить старую папку data/" +
                                     s.name, GetLastError());
                rollbackResources();
                showHelperError(error +
                                "\nТекущая версия оставлена без изменений.");
                launchOld();
                return 4;
            }
            s.backedUp = true;
        }
        if (!moveWithRetry(s.staged, s.target)) {
            error = withWinError("Не удалось установить новую папку data/" +
                                 s.name, GetLastError());
            rollbackResources();
            showHelperError(error + "\nВосстановлены предыдущие ресурсы.");
            launchOld();
            return 5;
        }
        s.installed = true;
    }
    if (!stagedResources.empty() && wxFileName::DirExists(stagedResources))
        removeDirRetry(stagedResources);

    // От предыдущего обновления мог остаться HeatControl.exe.old. Его нельзя
    // перезаписать простым MoveFileEx: если файл ещё занят (защитник, старый
    // экземпляр), получим ERROR_ACCESS_DENIED и обновление сорвётся.
    // Убираем старую резервную копию в сторону, освобождая имя backupExe.
    if (wxFileExists(backupExe)) {
        bool removed = false;
        for (int i = 0; i < 20 && !removed; ++i) {
            removed = DeleteFileW(backupExe.wc_str()) != 0 || !wxFileExists(backupExe);
            if (!removed) ::Sleep(200);
        }
        if (!removed) {
            const wxString stale = backupExe + wxString::Format(
                ".stale_%llu", static_cast<unsigned long long>(GetTickCount64()));
            if (!MoveFileExW(backupExe.wc_str(), stale.wc_str(), 0)) {
                error = withWinError("Не удалось убрать старую резервную копию программы",
                                     GetLastError());
                rollbackResources();
                showHelperError(error + "\nТекущая версия оставлена без изменений.");
                launchOld();
                return 4;
            }
        }
    }

    if (!moveWithRetry(targetExe, backupExe)) {
        error = withWinError("Не удалось сохранить старую версию программы",
                             GetLastError());
        rollbackResources();
        showHelperError(error + "\nТекущая версия оставлена без изменений.");
        launchOld();
        return 4;
    }

    if (!moveWithRetry(stagedExe, targetExe)) {
        error = withWinError("Не удалось установить новую версию программы",
                             GetLastError());
        const bool exeRestored =
            MoveFileExW(backupExe.wc_str(), targetExe.wc_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        rollbackResources();
        if (exeRestored) launchOld();
        showHelperError(error +
                        (exeRestored
                             ? "\nВосстановлена предыдущая версия."
                             : "\nНе удалось автоматически восстановить предыдущую версию."));
        return 5;
    }

    if (!launchExe(targetExe, error)) {
        // Новая версия не запустилась — возвращаем старую версию и справку.
        const wxString failed = targetExe + ".failed";
        bool exeRestored = false;
        if (MoveFileExW(targetExe.wc_str(), failed.wc_str(),
                        MOVEFILE_REPLACE_EXISTING)) {
            if (MoveFileExW(backupExe.wc_str(), targetExe.wc_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                exeRestored = true;
            }
        }
        const bool resourcesRestored = rollbackResources();
        if (exeRestored) launchOld();
        showHelperError(error +
                        (exeRestored
                             ? "\nНовая версия не запустилась, восстановлена предыдущая."
                             : "\nНовая версия не запустилась; автоматически восстановить предыдущую не удалось.") +
                        (resourcesRestored
                             ? ""
                             : "\nНе удалось восстановить старые ресурсы (data/*.old)."));
        return 6;
    }

    // Временную копию helper-а удалим при следующем запуске (CleanupUpdateTemp)
    // либо ОС при перезагрузке.
    const wxString self = CurrentExePath();
    if (!self.empty())
        MoveFileExW(self.wc_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    return 0;
}

} // namespace updates
