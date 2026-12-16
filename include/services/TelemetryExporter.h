#pragma once
// ============================================================
//  Экспорт телеметрии в CSV.
//
//  deviceId = 0 — все печи, иначе одна печь.
//  fromIso/toIso — границы периода (пустая строка = без ограничения).
//  Формат: UTF-8 с BOM, разделитель ';' — открывается в Excel.
// ============================================================
#include <string>

#include "data/Database.h"

struct TelemetryExportReport {
    int  rows    = 0;
    int  devices = 0;
    bool ok      = false;
};

class TelemetryExporter {
public:
    explicit TelemetryExporter(Database& db);

    bool run(const std::string& csvPath,
             int deviceId,
             const std::string& fromIso,
             const std::string& toIso,
             TelemetryExportReport& out);

    const std::string& lastError() const { return lastError_; }

private:
    Database&   db_;
    std::string lastError_;
};
