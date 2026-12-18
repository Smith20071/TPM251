#pragma once

#include <string>
#include <vector>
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

// Тексты шаблона тех. карты, которые можно перенести в существующую базу
// без перезаписи остальных справочников.
struct SeedCardText {
    std::string name;
    std::string material;
    std::string notes;
    std::string purpose;
};

struct TemplateTextStats {
    int matched = 0;
    int filledNotes = 0;
    int filledPurpose = 0;
    int differentNotes = 0;
    int differentPurpose = 0;
};

struct TemplateTextUpdateReport {
    int matched = 0;
    int updatedNotes = 0;
    int updatedPurpose = 0;
};

struct TemplateUpdateOffer {
    bool available = false;
    std::string fingerprint;
    std::vector<SeedCardText> cards;
    TemplateTextStats stats;
};

// Отметить текущий cards.csv из seed как уже обработанный.
bool markSeedCardsApplied(const wxString& dataDir, const wxString& seedDir);
bool saveCardsFingerprint(const wxString& dataDir, const std::string& fingerprint);

// Проверить, есть ли новый cards.csv и какие поля шаблонов отличаются от базы.
// available=true только если администратору есть что предложить обновить.
bool checkTemplateUpdate(Database& db,
                         const wxString& dataDir,
                         const wxString& seedDir,
                         TemplateUpdateOffer& out,
                         wxString& error);

// Заменить только notes и/или purpose у существующих шаблонов, найденных
// по паре «материал + название». Другие поля и таблицы не изменяются.
bool updateTemplateTexts(Database& db,
                         const std::vector<SeedCardText>& cards,
                         bool updateNotes,
                         bool updatePurpose,
                         TemplateTextUpdateReport& report,
                         wxString& error);

} // namespace seeddata
