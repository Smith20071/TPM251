#pragma once
// ============================================================
//  Импорт технологических карт (routes.csv из ZIP или папки).
//
//  Ссылки только по именам: материал карты, режимы, рецепты
//  (материал + название). id из файла не используются.
//  Существующая карта ищется по паре (материал, название) и
//  обновляется на месте — её id не меняется.
// ============================================================
#include <string>
#include <vector>

#include <wx/string.h>

#include "data/Database.h"

struct RouteImportStat {
    int rows    = 0;
    int created = 0;
    int updated = 0;
    int skipped = 0;
};

struct RouteImportReport {
    RouteImportStat routes;
    int  errors = 0;
    bool ok     = false;
    std::vector<wxString> problems;
};

enum class RouteDuplicate {
    Overwrite,
    Skip
};

class RouteImporter {
public:
    explicit RouteImporter(Database& db);

    bool validate(const std::string& path, bool createMissing,
                  RouteImportReport& out);

    bool run(const std::string& path, RouteDuplicate dup, bool createMissing,
             RouteImportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    struct Row {
        std::string name, material, notes;
        int    hard = 0;
        double thickness = 0.0;
        std::string mode[3], partMat[3], part[3];
        int line = 0;
    };

    bool loadAll(const std::string& path, RouteImportReport& out);
    bool process(bool write, RouteDuplicate dup, bool createMissing,
                 RouteImportReport& out);
    void addProblem(RouteImportReport& out, const wxString& text);

    Database&   db_;
    std::string lastError_;
    std::vector<Row> rows_;
};
