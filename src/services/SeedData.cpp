#include "services/SeedData.h"

#include "data/Database.h"
#include "services/ReferenceImporter.h"
#include "services/CsvUtil.h"
#include "utils/Sha256.h"

#include <wx/file.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <sqlite3.h>

#include <utility>

namespace seeddata {

namespace {

wxString cardsPath(const wxString& seedDir) {
    return seedDir + wxFILE_SEP_PATH + "cards.csv";
}

wxString markerPath(const wxString& dataDir) {
    return dataDir + wxFILE_SEP_PATH + "seed_cards.applied";
}

bool readBytes(const wxString& path, std::string& out) {
    out.clear();
    if (!wxFileExists(path)) return false;
    wxFile file(path, wxFile::read);
    if (!file.IsOpened()) return false;
    char buf[8192];
    for (;;) {
        const ssize_t n = file.Read(buf, sizeof(buf));
        if (n <= 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    return true;
}

std::string colText(sqlite3_stmt* st, int col) {
    const unsigned char* p = sqlite3_column_text(st, col);
    return p ? reinterpret_cast<const char*>(p) : "";
}

bool loadSeedCards(const wxString& seedDir,
                   std::vector<SeedCardText>& out,
                   wxString& error) {
    out.clear();
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
    std::string err;
    if (!csvutil::loadTable(cardsPath(seedDir).utf8_string(), header, rows, err)) {
        error = wxString::FromUTF8(err);
        if (error.IsEmpty()) error = "Не удалось прочитать cards.csv";
        return false;
    }
    const int cName = csvutil::findCol(header, {"названиекарты", "карта", "название"});
    const int cMat  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
    const int cNote = csvutil::findCol(header, {"примечание", "примечания"});
    const int cSign = csvutil::findCol(header, {"признакцели", "признак"});
    const int cPurpose = csvutil::findCol(header, {"назначение"});
    const int cTr   = csvutil::findCol(header, {"переход"});
    if (cName < 0 || cMat < 0) {
        error = "cards.csv: нужны колонки «Название карты» и «Материал»";
        return false;
    }
    out.reserve(rows.size());
    for (const auto& r : rows) {
        SeedCardText c;
        c.name = (cName < static_cast<int>(r.size())) ? r[cName] : "";
        c.material = (cMat < static_cast<int>(r.size())) ? r[cMat] : "";
        if (c.name.empty() || c.material.empty()) continue;
        if (cNote >= 0 && cNote < static_cast<int>(r.size())) c.notes = r[cNote];
        if (c.notes.empty() && cSign >= 0 && cSign < static_cast<int>(r.size()))
            c.notes = r[cSign];
        if (cPurpose >= 0 && cPurpose < static_cast<int>(r.size()))
            c.purpose = r[cPurpose];
        if (c.purpose.empty() && cTr >= 0 && cTr < static_cast<int>(r.size()))
            c.purpose = r[cTr];
        out.push_back(std::move(c));
    }
    return true;
}

bool cardsFingerprint(const wxString& seedDir, std::string& out, wxString& error) {
    std::string bytes;
    if (!readBytes(cardsPath(seedDir), bytes)) {
        error = "Не удалось прочитать cards.csv из data/seed";
        return false;
    }
    out = sha256::hash(bytes);
    return true;
}

bool fingerprintApplied(const wxString& dataDir, const std::string& fingerprint) {
    std::string bytes;
    if (!readBytes(markerPath(dataDir), bytes)) return false;
    wxString text = wxString::FromUTF8(bytes);
    text.Trim(true);
    text.Trim(false);
    return text == wxString::FromUTF8(fingerprint);
}

bool collectTemplateTextStats(Database& db,
                              const std::vector<SeedCardText>& cards,
                              TemplateTextStats& stats,
                              wxString& error) {
    stats = TemplateTextStats();
    sqlite3* h = db.handle();
    sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT r.notes, r.purpose FROM default_routes r "
        "JOIN materials m ON m.id = r.material_id "
        "WHERE m.name = ? AND r.name = ? ORDER BY r.id LIMIT 1";
    if (sqlite3_prepare_v2(h, sql, -1, &st, nullptr) != SQLITE_OK) {
        error = wxString::FromUTF8(sqlite3_errmsg(h));
        return false;
    }
    for (const auto& c : cards) {
        sqlite3_reset(st);
        sqlite3_clear_bindings(st);
        sqlite3_bind_text(st, 1, c.material.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, c.name.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(st);
        if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
            error = wxString::FromUTF8(sqlite3_errmsg(h));
            sqlite3_finalize(st);
            return false;
        }
        if (rc != SQLITE_ROW) continue;
        stats.matched++;
        const std::string notes = colText(st, 0);
        const std::string purpose = colText(st, 1);
        if (!notes.empty()) stats.filledNotes++;
        if (!purpose.empty()) stats.filledPurpose++;
        if (notes != c.notes) stats.differentNotes++;
        if (purpose != c.purpose) stats.differentPurpose++;
    }
    sqlite3_finalize(st);
    return true;
}

} // namespace

bool importStarterSet(Database& db,
                      const wxString& seedDir,
                      wxString& summary,
                      wxString& error) {
    summary.clear();
    error.clear();

    if (!wxFileName::DirExists(seedDir)) {
        error = "Папка стартовых справочников не найдена: " + seedDir;
        return false;
    }

    ReferenceImporter importer(db);
    RefImportReport report;
    if (!importer.validate(seedDir.utf8_string(), report)) {
        error = wxString::FromUTF8(importer.lastError());
        if (error.IsEmpty()) error = "Проверка стартовых справочников не пройдена";
        return false;
    }
    if (!importer.run(seedDir.utf8_string(), RefDuplicate::Overwrite, report)) {
        error = wxString::FromUTF8(importer.lastError());
        if (error.IsEmpty()) error = "Ошибка загрузки стартовых справочников";
        return false;
    }
    summary = wxString::Format("создано %d, обновлено %d, пропущено %d",
                               report.createdTotal(),
                               report.updatedTotal(),
                               report.skippedTotal());
    return true;
}

bool saveCardsFingerprint(const wxString& dataDir, const std::string& fingerprint) {
    wxFile file(markerPath(dataDir), wxFile::write);
    if (!file.IsOpened()) return false;
    const std::string text = fingerprint + "\n";
    const ssize_t written = file.Write(text.c_str(), text.size());
    return written >= 0 && static_cast<size_t>(written) == text.size();
}

bool markSeedCardsApplied(const wxString& dataDir, const wxString& seedDir) {
    std::string fingerprint;
    wxString error;
    if (!cardsFingerprint(seedDir, fingerprint, error)) return false;
    return saveCardsFingerprint(dataDir, fingerprint);
}

bool checkTemplateUpdate(Database& db,
                         const wxString& dataDir,
                         const wxString& seedDir,
                         TemplateUpdateOffer& out,
                         wxString& error) {
    out = TemplateUpdateOffer();
    error.clear();
    if (!wxFileExists(cardsPath(seedDir))) return true;

    if (!cardsFingerprint(seedDir, out.fingerprint, error)) return false;
    if (fingerprintApplied(dataDir, out.fingerprint)) return true;

    if (!loadSeedCards(seedDir, out.cards, error)) return false;
    if (!collectTemplateTextStats(db, out.cards, out.stats, error)) return false;

    out.available = out.stats.matched > 0 &&
                    (out.stats.differentNotes > 0 || out.stats.differentPurpose > 0);
    if (!out.available)
        saveCardsFingerprint(dataDir, out.fingerprint);
    return true;
}

bool updateTemplateTexts(Database& db,
                         const std::vector<SeedCardText>& cards,
                         bool updateNotes,
                         bool updatePurpose,
                         TemplateTextUpdateReport& report,
                         wxString& error) {
    report = TemplateTextUpdateReport();
    error.clear();
    sqlite3* h = db.handle();
    if (!h) {
        error = "База не открыта";
        return false;
    }
    if (!db.exec("BEGIN IMMEDIATE")) {
        error = wxString::FromUTF8(db.lastError());
        return false;
    }

    sqlite3_stmt* sel = nullptr;
    sqlite3_stmt* upd = nullptr;
    auto cleanup = [&]() {
        if (sel) { sqlite3_finalize(sel); sel = nullptr; }
        if (upd) { sqlite3_finalize(upd); upd = nullptr; }
    };
    auto fail = [&](const wxString& text) {
        db.exec("ROLLBACK");
        cleanup();
        error = text;
        return false;
    };

    const char* selSql =
        "SELECT r.id, r.notes, r.purpose FROM default_routes r "
        "JOIN materials m ON m.id = r.material_id "
        "WHERE m.name = ? AND r.name = ? ORDER BY r.id LIMIT 1";
    const char* updSql =
        "UPDATE default_routes SET notes = ?, purpose = ? WHERE id = ?";
    if (sqlite3_prepare_v2(h, selSql, -1, &sel, nullptr) != SQLITE_OK ||
        sqlite3_prepare_v2(h, updSql, -1, &upd, nullptr) != SQLITE_OK) {
        return fail(wxString::FromUTF8(sqlite3_errmsg(h)));
    }

    for (const auto& c : cards) {
        sqlite3_reset(sel);
        sqlite3_clear_bindings(sel);
        sqlite3_bind_text(sel, 1, c.material.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(sel, 2, c.name.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(sel);
        if (rc != SQLITE_ROW && rc != SQLITE_DONE)
            return fail(wxString::FromUTF8(sqlite3_errmsg(h)));
        if (rc != SQLITE_ROW) continue;

        report.matched++;
        const int id = sqlite3_column_int(sel, 0);
        const std::string oldNotes = colText(sel, 1);
        const std::string oldPurpose = colText(sel, 2);
        const std::string newNotes = updateNotes ? c.notes : oldNotes;
        const std::string newPurpose = updatePurpose ? c.purpose : oldPurpose;
        const bool changeNotes = updateNotes && newNotes != oldNotes;
        const bool changePurpose = updatePurpose && newPurpose != oldPurpose;
        if (changeNotes) report.updatedNotes++;
        if (changePurpose) report.updatedPurpose++;
        if (!changeNotes && !changePurpose) continue;

        sqlite3_reset(upd);
        sqlite3_clear_bindings(upd);
        sqlite3_bind_text(upd, 1, newNotes.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(upd, 2, newPurpose.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(upd, 3, id);
        if (sqlite3_step(upd) != SQLITE_DONE)
            return fail(wxString::FromUTF8(sqlite3_errmsg(h)));
    }

    cleanup();
    if (!db.exec("COMMIT")) {
        error = wxString::FromUTF8(db.lastError());
        return false;
    }
    return true;
}

} // namespace seeddata
