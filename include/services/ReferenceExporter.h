#pragma once
// ============================================================
//  Экспорт комплекта справочников в ZIP-архив.
//
//  Внутри — те же восемь CSV, которые читает ReferenceImporter:
//  материалы, режимы, среды, шаблоны, шаги шаблонов, справочные
//  карты, точки отпуска, предупреждения. Ссылки — по именам,
//  никаких id. Скрытые записи не выгружаются.
// ============================================================
#include <string>
#include <vector>

#include <wx/string.h>

#include "data/Database.h"

struct RefExportStat {
    int rows = 0;
};

struct RefExportReport {
    RefExportStat materials;
    RefExportStat modes;
    RefExportStat cooling;
    RefExportStat templates;
    RefExportStat steps;
    RefExportStat cards;
    RefExportStat points;
    RefExportStat zones;

    int totalRows() const;
    bool ok = false;
    std::vector<wxString> problems;
};

class ReferenceExporter {
public:
    explicit ReferenceExporter(Database& db);

    // Собрать восемь CSV и упаковать в архив zipPath.
    // Если архив уже существует — будет перезаписан.
    bool run(const std::string& zipPath, RefExportReport& out);

    const std::string& lastError() const { return lastError_; }

    // Имена файлов внутри архива (те же, что у импорта)
    static const std::vector<std::string>& fileNames();

private:
    Database&   db_;
    std::string lastError_;
};
