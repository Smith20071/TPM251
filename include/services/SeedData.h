#pragma once

#include <wx/string.h>

class Database;

// Стартовый набор справочников из data/seed (восемь CSV).
namespace seeddata {

// Проверяет набор и загружает его в базу (обычно — только что созданную).
// summary — короткий UTF-8-отчёт для журнала; error — причина ошибки.
bool importStarterSet(Database& db,
                      const wxString& seedDir,
                      wxString& summary,
                      wxString& error);

} // namespace seeddata
