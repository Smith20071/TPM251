#pragma once

#include <wx/string.h>

#include "services/UpdateInfo.h"

// Установка обновления: подготовка файла рядом с программой и helper,
// который дожидается выхода основного процесса и заменяет exe.
namespace updates {

// Текущий процесс запущен как helper (в командной строке есть --apply-update).
bool IsUpdaterHelperMode();

// Выполняется в режиме helper из App::OnRun. Возвращает код выхода.
int RunUpdaterHelper();

wxString CurrentExePath();
wxString UpdateTempDir();

// Проверка размера и SHA-256 файла.
bool VerifyFile(const wxString& path,
                long long expectedSize,
                const std::string& expectedSha256,
                wxString& error);

// Проверяет скачанный файл и копирует его в <targetExe>.new, затем
// повторно проверяет копию. При ошибке .new удаляется.
bool StageUpdate(const wxString& downloadedFile,
                 const wxString& targetExe,
                 const Manifest& manifest,
                 wxString& stagedExe,
                 wxString& error);

// Проверяет help.zip, безопасно распаковывает его в data/help.new рядом с
// целевым exe (с сохранением подпапок) и проверяет наличие index.html.
bool StageHelp(const wxString& helpZip,
               const wxString& targetExe,
               const Manifest& manifest,
               wxString& stagedHelpDir,
               wxString& error);

// Проверяет resources.zip и безопасно распаковывает его в data/resources.new
// (подпапки help/, sounds/, seed/). Проверяет обязательные файлы.
bool StageResources(const wxString& resourcesZip,
                    const wxString& targetExe,
                    const Manifest& manifest,
                    wxString& stagedResourcesDir,
                    wxString& error);

// Копирует текущий exe во временную папку и запускает его в режиме helper.
bool StartUpdaterHelper(const wxString& targetExe,
                        const wxString& stagedExe,
                        unsigned long parentPid,
                        wxString& error,
                        const wxString& stagedHelpDir = wxString(),
                        const wxString& stagedResourcesDir = wxString());

// По возможности удаляет временную папку обновлений (не трогает data/).
void CleanupUpdateTemp();

} // namespace updates
