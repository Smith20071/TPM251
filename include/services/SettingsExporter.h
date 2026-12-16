#pragma once
// ============================================================
//  Экспорт настроек программы в ZIP (внутри — settings.csv).
//
//  Что выгружается: общие параметры (app_settings), интерфейсы
//  связи (connections) и печи (devices). Пользователи не выгружаются.
//  Всё в одном CSV: Раздел; Имя; Параметр; Значение.
//  Ссылки — именами (печь ссылается на интерфейс по имени).
// ============================================================
#include <string>

#include "data/Database.h"

struct SettingsExportReport {
    int  general     = 0;
    int  connections = 0;
    int  devices     = 0;
    bool ok          = false;
};

class SettingsExporter {
public:
    explicit SettingsExporter(Database& db);

    bool run(const std::string& zipPath, SettingsExportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    Database&   db_;
    std::string lastError_;
};
