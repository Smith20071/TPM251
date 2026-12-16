#pragma once
// ============================================================
//  Экспорт рецептов в ZIP: recipes.csv + recipe_steps.csv.
//
//  Выгружается то, что пользователь видит в окне рецептов после
//  фильтра (parts — уже отфильтрованный список). Ссылки — именами:
//  материал, режим, среда. id не выгружаются.
// ============================================================
#include <string>
#include <vector>

#include "data/Models.h"

struct RecipeExportReport {
    int  recipes = 0;
    int  steps   = 0;
    bool ok      = false;
};

class RecipeExporter {
public:
    bool run(const std::string& zipPath,
             const std::vector<Part>& parts,
             RecipeExportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    std::string lastError_;
};
