#include "services/RecipeExporter.h"
#include "services/CsvWrite.h"
#include "utils/Logger.h"

#include <wx/string.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <string>
#include <vector>

using namespace csvwrite;

bool RecipeExporter::run(const std::string& zipPath,
                         const std::vector<Part>& parts,
                         RecipeExportReport& out) {
    out = RecipeExportReport();
    lastError_.clear();

    const std::string bom = "\xEF\xBB\xBF";

    std::string recipesCsv = bom +
        row({ U("Рецепт"), U("Материал"), U("Режим"), U("Среда"),
              U("Толщина, мм"), U("Примечание") });

    std::string stepsCsv = bom +
        row({ U("Рецепт"), U("Материал"), U("Шаг"), U("Температура"),
              U("Выход"), U("Выдержка") });

    for (const auto& p : parts) {
        if (p.hidden) continue;

        recipesCsv += row({ p.name, p.material_name, p.mode_name, p.cooling_name,
                            p.thickness > 0.0 ? num(p.thickness, 2) : std::string(),
                            p.notes });
        out.recipes++;

        for (const auto& s : p.steps) {
            if (s.temp <= 0) continue;
            stepsCsv += row({ p.name, p.material_name, numInt(s.number),
                              numInt(s.temp), numInt(s.rate_min),
                              numInt(s.hold_min) });
            out.steps++;
        }
    }

    const wxString zipName = wxString::FromUTF8(zipPath.c_str());
    wxFFileOutputStream file(zipName);
    if (!file.IsOk()) {
        lastError_ = U("не удалось создать файл архива");
        return false;
    }

    wxZipOutputStream zip(file);

    const std::pair<const char*, const std::string*> files[] = {
        { "recipes.csv",      &recipesCsv },
        { "recipe_steps.csv", &stepsCsv },
    };

    for (const auto& f : files) {
        const std::string& data = *f.second;
        if (!zip.PutNextEntry(wxString::FromUTF8(f.first))) {
            lastError_ = U("не удалось добавить в архив файл ") + f.first;
            return false;
        }
        if (!data.empty() && zip.Write(data.data(), data.size()).LastWrite() != data.size()) {
            lastError_ = U("ошибка записи в архив файла ") + f.first;
            return false;
        }
    }

    if (!zip.Close() || !file.Close()) {
        lastError_ = U("ошибка записи архива");
        return false;
    }

    out.ok = true;
    Logger::info(wxString::Format(
        "Экспорт рецептов: %s, рецептов %d, шагов %d",
        zipName, out.recipes, out.steps).ToStdString());
    return true;
}
