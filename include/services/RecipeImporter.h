#pragma once
// ============================================================
//  Импорт рецептов из ZIP или папки (recipes.csv + recipe_steps.csv).
//
//  Связи не ломаются: id из файла не используются. Рецепт ищется по
//  паре (материал, название); при совпадении строка обновляется на месте
//  (id остаётся прежним), шаги перезаписываются. Ничего не удаляется.
//  Всё в одной транзакции, в конце — PRAGMA foreign_key_check.
// ============================================================
#include <string>
#include <vector>

#include <wx/string.h>

#include "data/Database.h"

struct RecipeImportStat {
    int rows    = 0;
    int created = 0;
    int updated = 0;
    int skipped = 0;
};

struct RecipeImportReport {
    RecipeImportStat recipes;
    RecipeImportStat steps;

    int  errors = 0;
    bool ok     = false;
    std::vector<wxString> problems;
};

enum class RecipeDuplicate {
    Overwrite,
    Skip
};

class RecipeImporter {
public:
    explicit RecipeImporter(Database& db);

    bool validate(const std::string& path, bool createMissing,
                  RecipeImportReport& out);

    bool run(const std::string& path, RecipeDuplicate dup, bool createMissing,
             RecipeImportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    struct RecipeRow {
        std::string name, material, mode, cooling, notes;
        double thickness = 0.0;
        int line = 0;
    };
    struct StepRow {
        std::string recipe, material;
        int number = 0;
        int temp = 0, rate = 0, hold = 0;
        int line = 0;
    };

    bool loadAll(const std::string& path, RecipeImportReport& out);
    bool process(bool write, RecipeDuplicate dup, bool createMissing,
                 RecipeImportReport& out);
    void addProblem(RecipeImportReport& out, const wxString& text);

    Database&   db_;
    std::string lastError_;

    std::vector<RecipeRow> recipes_;
    std::vector<StepRow>   steps_;
};
