#pragma once
// ============================================================
//  Импорт настроек из ZIP/папки (settings.csv).
//
//  Внутри: общие параметры (app_settings), интерфейсы связи и печи.
//  Пользователи не импортируются. Параметры применяются как есть,
//  значения проверяются; всё в одной транзакции.
// ============================================================
#include <string>
#include <vector>

#include <wx/string.h>

#include "data/Database.h"

struct SettingsImportStat {
    int rows    = 0;
    int created = 0;
    int updated = 0;
    int skipped = 0;
};

struct SettingsImportReport {
    SettingsImportStat general;
    SettingsImportStat connections;
    SettingsImportStat devices;

    int  errors = 0;
    bool ok     = false;
    std::vector<wxString> problems;
};

class SettingsImporter {
public:
    explicit SettingsImporter(Database& db);

    bool validate(const std::string& path, SettingsImportReport& out);
    bool run(const std::string& path, SettingsImportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    struct Row {
        std::string section, name, param, value;
        int line = 0;
    };

    bool loadAll(const std::string& path, SettingsImportReport& out);
    bool process(bool write, SettingsImportReport& out);
    void addProblem(SettingsImportReport& out, const wxString& text);

    Database&   db_;
    std::string lastError_;
    std::vector<Row> rows_;
};
