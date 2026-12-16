#include "services/RouteImporter.h"
#include "services/ArchiveUtil.h"
#include "services/CsvUtil.h"

#include <map>
#include <algorithm>
#include <sqlite3.h>

#include <wx/filename.h>

#include "utils/Logger.h"

namespace {

struct Stmt {
    sqlite3_stmt* st = nullptr;
    bool ok = false;

    Stmt(sqlite3* db, const char* sql) {
        ok = sqlite3_prepare_v2(db, sql, -1, &st, nullptr) == SQLITE_OK;
    }
    ~Stmt() { if (st) sqlite3_finalize(st); }

    void text(int i, const std::string& v) {
        sqlite3_bind_text(st, i, v.c_str(), -1, SQLITE_TRANSIENT);
    }
    void i32(int i, int v)  { sqlite3_bind_int(st, i, v); }
    void dbl(int i, double v) { sqlite3_bind_double(st, i, v); }
    void null(int i)        { sqlite3_bind_null(st, i); }
    bool done()             { return ok && sqlite3_step(st) == SQLITE_DONE; }
};

int lastId(sqlite3* db) { return static_cast<int>(sqlite3_last_insert_rowid(db)); }

std::map<std::string, int> loadNameIds(sqlite3* db, const char* sql) {
    std::map<std::string, int> out;
    Stmt s(db, sql);
    if (!s.ok) return out;
    while (sqlite3_step(s.st) == SQLITE_ROW) {
        const unsigned char* n = sqlite3_column_text(s.st, 1);
        if (n) out[reinterpret_cast<const char*>(n)] = sqlite3_column_int(s.st, 0);
    }
    return out;
}

} // namespace

RouteImporter::RouteImporter(Database& db) : db_(db) {}

void RouteImporter::addProblem(RouteImportReport& out, const wxString& text) {
    if (out.problems.size() < 300) out.problems.push_back(text);
    out.errors++;
}

bool RouteImporter::loadAll(const std::string& path, RouteImportReport& out) {
    rows_.clear();

    std::string dir = path + "\\";
    archiveutil::TempDir tempArchive;
    {
        const wxString in = wxString::FromUTF8(path.c_str());
        if (!wxFileName::DirExists(in)) {
            if (!wxFileName::FileExists(in)) {
                lastError_ = wxString("Не найдена папка или архив: " + in).utf8_string();
                addProblem(out, wxString::FromUTF8(lastError_));
                return false;
            }
            std::string err;
            if (!tempArchive.unpack(path, err)) {
                lastError_ = wxString("Архив не распакован: " + wxString::FromUTF8(err))
                                 .utf8_string();
                addProblem(out, wxString::FromUTF8(lastError_));
                return false;
            }
            dir = tempArchive.path().utf8_string() + "\\";
        }
    }

    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
    std::string err;

    if (!csvutil::loadTable(dir + "routes.csv", header, rows, err)) {
        lastError_ = wxString("routes.csv: " + wxString::FromUTF8(err)).utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    const int cName  = csvutil::findCol(header, {"названиекарты", "карта", "название"});
    const int cMat   = csvutil::findCol(header, {"материал", "марка", "маркастали"});
    const int cHard  = csvutil::findCol(header, {"целеваятвёрдость", "целеватвердость",
                                                 "твёрдость", "твердость", "hrc"});
    const int cThick = csvutil::findCol(header, {"толщина", "толщинамм"});
    const int cNote  = csvutil::findCol(header, {"примечание"});

    if (cName < 0 || cMat < 0) {
        lastError_ = wxString("routes.csv: нужны колонки «Название карты» и «Материал»").utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    int cMode[3], cPartMat[3], cPart[3];
    for (int k = 0; k < 3; ++k) {
        const std::string idx = std::to_string(k + 1);
        const std::string modeNames[2] = { "режим" + idx, "операция" + idx };
        cMode[k] = csvutil::findCol(header, { modeNames[0].c_str(), modeNames[1].c_str() });
        cPartMat[k] = csvutil::findCol(header, {
            ("материалрецепта" + idx).c_str(), ("материал" + idx).c_str() });
        cPart[k] = csvutil::findCol(header, { ("рецепт" + idx).c_str(), ("рецепт" + idx).c_str() });
    }

    int line = 1;
    for (const auto& r : rows) {
        ++line;
        Row x;
        x.line = line;
        x.name = (cName < static_cast<int>(r.size())) ? r[cName] : "";
        if (x.name.empty()) continue;
        x.material = (cMat < static_cast<int>(r.size())) ? r[cMat] : "";
        if (cHard  >= 0 && cHard  < static_cast<int>(r.size())) x.hard = csvutil::toInt(r[cHard]);
        if (cThick >= 0 && cThick < static_cast<int>(r.size())) x.thickness = csvutil::toDouble(r[cThick]);
        if (cNote  >= 0 && cNote  < static_cast<int>(r.size())) x.notes = r[cNote];
        for (int k = 0; k < 3; ++k) {
            if (cMode[k] >= 0 && cMode[k] < static_cast<int>(r.size())) x.mode[k] = r[cMode[k]];
            if (cPartMat[k] >= 0 && cPartMat[k] < static_cast<int>(r.size()))
                x.partMat[k] = r[cPartMat[k]];
            if (cPart[k] >= 0 && cPart[k] < static_cast<int>(r.size()))
                x.part[k] = r[cPart[k]];
        }
        rows_.push_back(x);
        out.routes.rows++;
    }

    return true;
}

bool RouteImporter::validate(const std::string& path, bool createMissing,
                             RouteImportReport& out) {
    out = RouteImportReport();
    if (!loadAll(path, out)) return false;
    return process(false, RouteDuplicate::Skip, createMissing, out);
}

bool RouteImporter::run(const std::string& path, RouteDuplicate dup,
                        bool createMissing, RouteImportReport& out) {
    out = RouteImportReport();
    if (!loadAll(path, out)) return false;
    return process(true, dup, createMissing, out);
}

bool RouteImporter::process(bool write, RouteDuplicate dup, bool createMissing,
                            RouteImportReport& out) {
    sqlite3* db = db_.handle();
    if (!db) {
        lastError_ = wxString("база не открыта").utf8_string();
        return false;
    }

    if (write) {
        if (!db_.exec("BEGIN")) {
            lastError_ = db_.lastError();
            return false;
        }
    }

    std::map<std::string, int> matIds  = loadNameIds(db, "SELECT id, name FROM materials");
    std::map<std::string, int> modeIds = loadNameIds(db, "SELECT id, name FROM modes");

    auto resolve = [&](std::map<std::string, int>& map, const std::string& name,
                       const char* insertSql) -> bool {
        if (name.empty()) return true;
        if (map.count(name)) return true;
        if (!createMissing) return false;
        if (!write) {
            map[name] = -1;
            return true;
        }
        Stmt s(db, insertSql);
        s.text(1, name);
        if (!s.done()) return false;
        map[name] = lastId(db);
        return true;
    };

    // Рецепт по (материал, название): 0 = не найден, -1 = неоднозначно
    auto findPart = [&](const std::string& mat, const std::string& name) -> int {
        if (mat.empty() || name.empty()) return 0;
        Stmt q(db, "SELECT p.id FROM parts p JOIN materials m ON m.id = p.material_id "
                   "WHERE m.name=? AND p.name=?");
        q.text(1, mat);
        q.text(2, name);
        int found = 0;
        int id = 0;
        if (q.ok) {
            while (sqlite3_step(q.st) == SQLITE_ROW) {
                id = sqlite3_column_int(q.st, 0);
                ++found;
            }
        }
        if (found > 1) return -1;
        return found == 1 ? id : 0;
    };

    for (const auto& r : rows_) {
        if (r.material.empty()) {
            out.routes.skipped++;
            addProblem(out, wxString::Format("Карта «%s» (строка %d) пропущена: не указан материал",
                                             wxString::FromUTF8(r.name), r.line));
            continue;
        }

        if (!resolve(matIds, r.material, "INSERT INTO materials (name) VALUES (?)")) {
            out.routes.skipped++;
            addProblem(out, wxString::Format("Карта «%s» (строка %d) пропущена: нет материала «%s»",
                                             wxString::FromUTF8(r.name), r.line,
                                             wxString::FromUTF8(r.material)));
            continue;
        }

        int modeId[3] = { 0, 0, 0 };
        int partId[3] = { 0, 0, 0 };
        bool bad = false;

        for (int k = 0; k < 3 && !bad; ++k) {
            // Операция пустая — пропускаем
            if (r.mode[k].empty() && r.part[k].empty() && r.partMat[k].empty())
                continue;

            if (!r.mode[k].empty()) {
                if (!resolve(modeIds, r.mode[k], "INSERT INTO modes (name) VALUES (?)")) {
                    out.routes.skipped++;
                    addProblem(out, wxString::Format(
                        "Карта «%s» (строка %d) пропущена: нет режима «%s»",
                        wxString::FromUTF8(r.name), r.line, wxString::FromUTF8(r.mode[k])));
                    bad = true;
                    break;
                }
                modeId[k] = modeIds[r.mode[k]];
            }

            if (!r.part[k].empty()) {
                if (r.partMat[k].empty() || r.mode[k].empty()) {
                    out.routes.skipped++;
                    addProblem(out, wxString::Format(
                        "Карта «%s» (строка %d) пропущена: у рецепта операции %d не указан "
                        "режим или материал рецепта",
                        wxString::FromUTF8(r.name), r.line, k + 1));
                    bad = true;
                    break;
                }
                const int pid = findPart(r.partMat[k], r.part[k]);
                if (pid < 0) {
                    out.routes.skipped++;
                    addProblem(out, wxString::Format(
                        "Карта «%s» (строка %d) пропущена: рецепт «%s» / «%s» неоднозначен",
                        wxString::FromUTF8(r.name), r.line,
                        wxString::FromUTF8(r.partMat[k]), wxString::FromUTF8(r.part[k])));
                    bad = true;
                    break;
                }
                if (pid == 0) {
                    out.routes.skipped++;
                    addProblem(out, wxString::Format(
                        "Карта «%s» (строка %d) пропущена: нет рецепта «%s» (материал «%s»). "
                        "Сначала импортируйте рецепты",
                        wxString::FromUTF8(r.name), r.line,
                        wxString::FromUTF8(r.part[k]), wxString::FromUTF8(r.partMat[k])));
                    bad = true;
                    break;
                }
                partId[k] = pid;
            }
        }
        if (bad) continue;

        const int matId = matIds[r.material];

        // Существующая карта по (материал, название)
        int existingId = 0;
        int foundCount = 0;
        if (matId > 0) {
            Stmt q(db, "SELECT id FROM routes WHERE material_id=? AND name=?");
            q.i32(1, matId);
            q.text(2, r.name);
            if (q.ok) {
                while (sqlite3_step(q.st) == SQLITE_ROW) {
                    existingId = sqlite3_column_int(q.st, 0);
                    ++foundCount;
                }
            }
        }

        if (foundCount > 1) {
            out.routes.skipped++;
            addProblem(out, wxString::Format(
                "Карта «%s» / «%s» (строка %d) пропущена: в базе несколько карт с таким "
                "названием и материалом", wxString::FromUTF8(r.material),
                wxString::FromUTF8(r.name), r.line));
            continue;
        }

        if (foundCount == 1 && dup == RouteDuplicate::Skip) {
            out.routes.skipped++;
            continue;
        }

        if (!write) {
            if (foundCount == 1) out.routes.updated++;
            else                 out.routes.created++;
            continue;
        }

        if (foundCount == 1) {
            Stmt s(db, "UPDATE routes SET hard_target=?, thickness=?, "
                       "mode1_id=?, mode2_id=?, mode3_id=?, part1_id=?, part2_id=?, part3_id=?, "
                       "notes=?, updated_at=datetime('now','localtime') WHERE id=?");
            s.i32(1, r.hard);
            if (r.thickness > 0.0) s.dbl(2, r.thickness); else s.null(2);
            for (int k = 0; k < 3; ++k) {
                if (modeId[k] > 0) s.i32(3 + k, modeId[k]); else s.null(3 + k);
                if (partId[k] > 0) s.i32(6 + k, partId[k]); else s.null(6 + k);
            }
            s.text(9, r.notes);
            s.i32(10, existingId);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.routes.updated++;
        } else {
            Stmt s(db, "INSERT INTO routes (name, material_id, hard_target, thickness, "
                       "mode1_id, mode2_id, mode3_id, part1_id, part2_id, part3_id, notes) "
                       "VALUES (?,?,?,?,?,?,?,?,?,?,?)");
            s.text(1, r.name);
            s.i32(2, matId);
            s.i32(3, r.hard);
            if (r.thickness > 0.0) s.dbl(4, r.thickness); else s.null(4);
            for (int k = 0; k < 3; ++k) {
                if (modeId[k] > 0) s.i32(5 + k, modeId[k]); else s.null(5 + k);
                if (partId[k] > 0) s.i32(8 + k, partId[k]); else s.null(8 + k);
            }
            s.text(11, r.notes);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.routes.created++;
        }
    }

    if (write) {
        Stmt fk(db, "PRAGMA foreign_key_check");
        if (fk.ok && sqlite3_step(fk.st) == SQLITE_ROW) {
            db_.exec("ROLLBACK");
            lastError_ = wxString("нарушена целостность ссылок — импорт отменён").utf8_string();
            return false;
        }
        if (!db_.exec("COMMIT")) {
            db_.exec("ROLLBACK");
            lastError_ = db_.lastError();
            return false;
        }
    }

    out.ok = (out.errors == 0);
    return true;
}
