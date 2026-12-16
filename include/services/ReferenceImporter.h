#pragma once
// ============================================================
//  Импорт комплекта справочников: восемь CSV из одной папки.
//  Всё проверяется до записи и пишется в одной транзакции.
//  Записи с неразрешимыми ссылками пропускаются («мягкий» режим),
//  остальные импортируются.
// ============================================================
#include <string>
#include <vector>

#include <wx/string.h>

#include "data/Database.h"

// Статистика по одной таблице
struct RefStat {
    int rows    = 0;   // строк прочитано
    int created = 0;
    int updated = 0;
    int skipped = 0;
    int errors  = 0;
};

// Полный отчёт по комплекту
struct RefImportReport {
    RefStat materials;
    RefStat modes;
    RefStat cooling;
    RefStat templates;
    RefStat steps;
    RefStat cards;
    RefStat points;
    RefStat zones;

    int  errors = 0;
    bool ok     = false;
    std::vector<wxString> problems;   // первые N проблем с пояснением

    int createdTotal() const;
    int updatedTotal() const;
    int skippedTotal() const;
};

enum class RefDuplicate {
    Overwrite,   // перезаписать существующие
    Skip         // пропустить существующие
};

class ReferenceImporter {
public:
    explicit ReferenceImporter(Database& db);

    // Проверить комплект без записи: сколько строк, что будет пропущено и почему
    bool validate(const std::string& folder, RefImportReport& out);

    // Импортировать комплект (одна транзакция)
    bool run(const std::string& folder, RefDuplicate dup, RefImportReport& out);

    const std::string& lastError() const { return lastError_; }

    // Имена файлов комплекта
    static const std::vector<std::string>& fileNames();

private:
    struct Tpl {
        std::string name, material, mode, cooling, sign, notes;
        int hardMin = 0, hardMax = 0;
        int line = 0;
    };
    struct StepRow {
        std::string tpl;
        int    number  = 0;
        int    temp    = 0;
        int    minRate = 0;
        double cRate   = 0.0;
        int    minHold = 0;
        double cHold   = 0.0;
        int    line    = 0;
    };
    struct CardRow {
        std::string name, material, sign, transition;
        int hardMin = 0, hardMax = 0;
        std::vector<std::string> ops;
        int line = 0;
    };
    struct PointRow {
        std::string material, mode, quench, source, status, notes;
        int    temp = 0, hardMin = 0, hardMax = 0, section = 0;
        double hrc = 0.0, hold = 0.0;
        int    line = 0;
    };
    struct ZoneRow {
        std::string material, mode, kind, action, trust, source, notes;
        int tFrom = 0, tTo = 0;
        int line = 0;
    };
    struct NamedRow {
        std::string name, gost, group, notes;
        int extraTab = 0;
        int line = 0;
    };

    bool loadAll(const std::string& folder, RefImportReport& out);
    bool process(bool write, RefDuplicate dup, RefImportReport& out);

    void addProblem(RefImportReport& out, const wxString& text);

    Database&   db_;
    std::string lastError_;

    std::vector<NamedRow> materials_;
    std::vector<NamedRow> modes_;
    std::vector<NamedRow> coolings_;
    std::vector<Tpl>      tpls_;
    std::vector<StepRow>  steps_;
    std::vector<CardRow>  cards_;
    std::vector<PointRow> points_;
    std::vector<ZoneRow>  zones_;
};
