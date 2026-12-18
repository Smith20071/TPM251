#pragma once

#include <wx/string.h>
#include "data/Models.h"

// Условия отбора записей журнала. Все заданные условия объединяются по И.
struct LogFilter {
    int device_id = -1;       // -1 — любая печь, 0 — события без печи
    int event_id = 0;         // 0 — любое событие
    int operator_id = -1;     // -1 — любой оператор, 0 — без оператора
    wxString search;          // подстрока без учёта регистра
    bool hasPeriod = false;
    wxString from;            // "YYYY-MM-DD HH:MM:SS" включительно
    wxString to;              // "YYYY-MM-DD HH:MM:SS" включительно
};

// Совпадает ли запись с условиями. Даты в LogEntry.created_at хранятся
// в виде "YYYY-MM-DD HH:MM:SS", поэтому границы можно сравнивать как строки.
bool matchesLogFilter(const LogEntry& entry, const LogFilter& filter);
