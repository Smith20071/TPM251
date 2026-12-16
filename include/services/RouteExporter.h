#pragma once
// ============================================================
//  Экспорт технологических карт в ZIP (routes.csv).
//
//  Выгружается отфильтрованный список карт. Ссылки — именами:
//  материал карты, режимы, рецепты (материал + название).
//  id не выгружаются.
// ============================================================
#include <string>
#include <vector>

#include "data/Models.h"
#include "data/PartRepository.h"

struct RouteExportReport {
    int  routes = 0;
    bool ok     = false;
};

class RouteExporter {
public:
    bool run(const std::string& zipPath,
             const std::vector<Route>& routes,
             PartRepository& parts,
             RouteExportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    std::string lastError_;
};
