#include "services/UpdateInstaller.h"

#include "utils/Sha256.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/utils.h>

#include <windows.h>
#include <shellapi.h>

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

bool StartUpdaterHelper(const wxString& targetExe,
                        const wxString& stagedExe,
                        unsigned long parentPid,
                        wxString& error) {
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

    if (!moveWithRetry(targetExe, backupExe)) {
        error = withWinError("Не удалось сохранить старую версию программы",
                             GetLastError());
        showHelperError(error + "\nТекущая версия оставлена без изменений.");
        return 4;
    }

    if (!moveWithRetry(stagedExe, targetExe)) {
        error = withWinError("Не удалось установить новую версию программы",
                             GetLastError());
        MoveFileExW(backupExe.wc_str(), targetExe.wc_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        wxString ignored;
        launchExe(targetExe, ignored);
        showHelperError(error + "\nВосстановлена предыдущая версия.");
        return 5;
    }

    if (!launchExe(targetExe, error)) {
        // Новая версия не запустилась — возвращаем старую.
        const wxString failed = targetExe + ".failed";
        if (MoveFileExW(targetExe.wc_str(), failed.wc_str(),
                        MOVEFILE_REPLACE_EXISTING)) {
            if (MoveFileExW(backupExe.wc_str(), targetExe.wc_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                wxString ignored;
                launchExe(targetExe, ignored);
            }
        }
        showHelperError(error + "\nНовая версия не запустилась, "
                        "восстановлена предыдущая.");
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
