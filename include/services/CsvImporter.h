#pragma once
#include <string>
#include <vector>
#include <wx/string.h>
#include "data/Models.h"
#include "data/Database.h"
#include "data/DefaultRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"

// ============================================================
//  Результат импорта (для отчёта)
// ============================================================
struct ImportReport {
    int createdDefaults     = 0;
    int overwrittenDefaults = 0;
    int skippedDefaults     = 0;

    int createdMaterials = 0;
    int createdModes     = 0;
    int createdCoolings  = 0;

    int errors = 0;
    std::vector<wxString> errorMessages;
};

// ============================================================
//  Режим обработки дублей
// ============================================================
enum class DuplicateMode {
    Ask,
    SkipAll,
    OverwriteAll
};

// ============================================================
//  Одна разобранная строка CSV (публичная — нужна для предпросмотра)
// ============================================================
struct ParsedRow {
    int    lineNumber = 0;
    std::string material;
    std::string gost;
    std::string group;
    std::string mode;
    std::string cooling;
    std::string name;
    std::string notes;
    std::vector<DefaultStep> steps;
};

// ============================================================
//  Парсер и импортёр CSV со справочными режимами
// ============================================================
class CsvImporter {
public:
    CsvImporter(Database& db,
                DefaultRepository&  defaults,
                MaterialRepository& materials,
                ModeRepository&     modes,
                CoolingRepository&  coolings);

    // Прочитать файл (без записи в БД), вернуть строки для предпросмотра
    bool previewRows(const std::string& filePath,
                     std::vector<ParsedRow>& outRows,
                     ImportReport& outReport);

    // Выполнить импорт
    bool run(const std::string& filePath,
             DuplicateMode duplicateMode,
             ImportReport& outReport);

    const std::string& lastError() const { return last_error_; }

private:
    // Чтение CSV (общая логика для previewRows и run)
    bool readFile(const std::string& filePath,
                  std::vector<ParsedRow>& out,
                  ImportReport& report);

    int resolveMaterial(const std::string& name, const std::string& gost,
                        const std::string& group, ImportReport& report);
    int resolveMode(const std::string& name, ImportReport& report);
    int resolveCooling(const std::string& name, ImportReport& report);

    Database&           db_;
    DefaultRepository&  defaults_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  coolings_;
    std::string         last_error_;
};