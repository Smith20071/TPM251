#pragma once
#include <wx/string.h>
#include "data/Database.h"
#include "modbus/DeviceState.h"

// ============================================================
//  Сквозной лог телеметрии.
//  Статический фасад: одна точка записи из DeviceThread,
//  без передачи репозитория через конструкторы.
// ============================================================
class TelemetryLog {
public:
    // Привязка к БД, вызывается один раз в App::OnInit
    static void init(Database* db);

    // Запись одной точки. Вызывается из DeviceThread::pollOnce.
    // Если state.connected == false — не пишет.
    static void write(const DeviceState& state);

    // Очистка старых точек (для будущей команды «удалить историю»)
    static bool purgeOlderThan(const wxString& isoDateTime);

    static const wxString& lastError() { return lastError_; }

private:
    static Database* db_;
    static wxString  lastError_;
};