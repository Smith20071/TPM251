#include "services/RouteExporter.h"
#include "services/CsvWrite.h"
#include "utils/Logger.h"

#include <wx/string.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <string>
#include <vector>

using namespace csvwrite;

namespace {

// Материал рецепта по id (у Route есть только имя рецепта)
std::string partMaterial(PartRepository& parts, int partId) {
    if (partId <= 0) return std::string();
    Part p;
    if (!parts.getById(partId, p)) return std::string();
    return p.material_name;
}

} // namespace

bool RouteExporter::run(const std::string& zipPath,
                        const std::vector<Route>& routes,
                        PartRepository& parts,
                        RouteExportReport& out) {
    out = RouteExportReport();
    lastError_.clear();

    const std::string bom = "\xEF\xBB\xBF";

    std::string csv = bom + row({
        U("Название карты"), U("Материал"), U("Целевая твёрдость"), U("Толщина"),
        U("Примечание"),
        U("Режим 1"), U("Материал рецепта 1"), U("Рецепт 1"),
        U("Режим 2"), U("Материал рецепта 2"), U("Рецепт 2"),
        U("Режим 3"), U("Материал рецепта 3"), U("Рецепт 3"),
    });

    for (const auto& r : routes) {
        csv += row({
            r.name, r.material_name, numInt(r.hard_target),
            r.thickness > 0.0 ? num(r.thickness, 2) : std::string(),
            r.notes,
            r.mode1_name, partMaterial(parts, r.part1_id), r.part1_name,
            r.mode2_name, partMaterial(parts, r.part2_id), r.part2_name,
            r.mode3_name, partMaterial(parts, r.part3_id), r.part3_name,
        });
        out.routes++;
    }

    const wxString zipName = wxString::FromUTF8(zipPath.c_str());
    wxFFileOutputStream file(zipName);
    if (!file.IsOk()) {
        lastError_ = U("не удалось создать файл архива");
        return false;
    }

    wxZipOutputStream zip(file);
    if (!zip.PutNextEntry("routes.csv")) {
        lastError_ = U("не удалось добавить в архив routes.csv");
        return false;
    }
    if (!csv.empty() &&
        zip.Write(csv.data(), csv.size()).LastWrite() != csv.size()) {
        lastError_ = U("ошибка записи в архив routes.csv");
        return false;
    }

    if (!zip.Close() || !file.Close()) {
        lastError_ = U("ошибка записи архива");
        return false;
    }

    out.ok = true;
    Logger::info(wxString::Format("Экспорт технологических карт: %s, карт %d",
                                  zipName, out.routes).ToStdString());
    return true;
}
