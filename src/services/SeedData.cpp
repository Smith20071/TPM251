#include "services/SeedData.h"

#include "data/Database.h"
#include "services/ReferenceImporter.h"

#include <wx/filefn.h>
#include <wx/filename.h>

namespace seeddata {

bool importStarterSet(Database& db,
                      const wxString& seedDir,
                      wxString& summary,
                      wxString& error) {
    summary.clear();
    error.clear();

    if (!wxFileName::DirExists(seedDir)) {
        error = "Папка стартовых справочников не найдена: " + seedDir;
        return false;
    }

    ReferenceImporter importer(db);
    RefImportReport report;
    if (!importer.validate(seedDir.utf8_string(), report)) {
        error = wxString::FromUTF8(importer.lastError());
        if (error.IsEmpty()) error = "Проверка стартовых справочников не пройдена";
        return false;
    }
    if (!importer.run(seedDir.utf8_string(), RefDuplicate::Overwrite, report)) {
        error = wxString::FromUTF8(importer.lastError());
        if (error.IsEmpty()) error = "Ошибка загрузки стартовых справочников";
        return false;
    }
    summary = wxString::Format("создано %d, обновлено %d, пропущено %d",
                               report.createdTotal(),
                               report.updatedTotal(),
                               report.skippedTotal());
    return true;
}

} // namespace seeddata
