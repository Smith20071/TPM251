#pragma once

#include <wx/string.h>

#include "services/UpdateInfo.h"

namespace updates {

// Распаковывает единый ZIP-пакет (manifest + exe + help.zip + resources.zip),
// проверяет внутренний манифест и подготавливает файлы к установке.
// Исходный пакет должен уже быть проверен по package.size/package.sha256.
bool PreparePackageUpdate(const wxString& packageFile,
                          const wxString& targetExe,
                          const Manifest& packageManifest,
                          wxString& stagedExe,
                          wxString& stagedHelpDir,
                          wxString& stagedResourcesDir,
                          Manifest& fullManifest,
                          wxString& error);

} // namespace updates
