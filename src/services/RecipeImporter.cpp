#include "services/RecipeImporter.h"
#include "services/ArchiveUtil.h"
#include "services/CsvUtil.h"

#include <map>
#include <set>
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

std::string keyOf(const std::string& material, const std::string& name) {
    return material + "\x1F" + name;
}

} // namespace

RecipeImporter::RecipeImporter(Database& db) : db_(db) {}

void RecipeImporter::addProblem(RecipeImportReport& out, const wxString& text) {
    if (out.problems.size() < 300) out.problems.push_back(text);
    out.errors++;
}

bool RecipeImporter::loadAll(const std::string& path, RecipeImportReport& out) {
    recipes_.clear();
    steps_.clear();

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

    // --- recipes.csv ---
    if (!csvutil::loadTable(dir + "recipes.csv", header, rows, err)) {
        lastError_ = wxString("recipes.csv: " + wxString::FromUTF8(err)).utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    const int cName  = csvutil::findCol(header, {"рецепт", "название", "название рецепта", "имя"});
    const int cMat   = csvutil::findCol(header, {"материал", "марка", "маркастали"});
    const int cMode  = csvutil::findCol(header, {"режим", "операция"});
    const int cCool  = csvutil::findCol(header, {"среда", "средаохлаждения"});
    const int cThick = csvutil::findCol(header, {"толщина", "толщинамм"});
    const int cNote  = csvutil::findCol(header, {"примечание"});

    if (cName < 0 || cMat < 0 || cMode < 0 || cCool < 0) {
        lastError_ = wxString("recipes.csv: нужны колонки «Рецепт», «Материал», "
                              "«Режим», «Среда»").utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    int line = 1;
    for (const auto& r : rows) {
        ++line;
        RecipeRow x;
        x.line = line;
        x.name = (cName < static_cast<int>(r.size())) ? r[cName] : "";
        if (x.name.empty()) continue;
        x.material = (cMat < static_cast<int>(r.size())) ? r[cMat] : "";
        x.mode     = (cMode < static_cast<int>(r.size())) ? r[cMode] : "";
        x.cooling  = (cCool < static_cast<int>(r.size())) ? r[cCool] : "";
        if (cThick >= 0 && cThick < static_cast<int>(r.size()))
            x.thickness = csvutil::toDouble(r[cThick]);
        if (cNote >= 0 && cNote < static_cast<int>(r.size()))
            x.notes = r[cNote];
        recipes_.push_back(x);
        out.recipes.rows++;
    }

    // --- recipe_steps.csv ---
    if (!csvutil::loadTable(dir + "recipe_steps.csv", header, rows, err)) {
        lastError_ = wxString("recipe_steps.csv: " + wxString::FromUTF8(err)).utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    const int sName = csvutil::findCol(header, {"рецепт", "название", "название рецепта"});
    const int sMat  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
    const int sNum  = csvutil::findCol(header, {"шаг", "номер шага"});
    const int sTemp = csvutil::findCol(header, {"температура", "температура c"});
    const int sRate = csvutil::findCol(header, {"выход", "время выхода", "нагрев"});
    const int sHold = csvutil::findCol(header, {"выдержка"});

    if (sName < 0 || sMat < 0 || sTemp < 0) {
        lastError_ = wxString("recipe_steps.csv: нужны колонки «Рецепт», «Материал», "
                              "«Температура»").utf8_string();
        addProblem(out, wxString::FromUTF8(lastError_));
        return false;
    }

    line = 1;
    for (const auto& r : rows) {
        ++line;
        StepRow s;
        s.line     = line;
        s.recipe   = (sName < static_cast<int>(r.size())) ? r[sName] : "";
        s.material = (sMat  < static_cast<int>(r.size())) ? r[sMat]  : "";
        if (s.recipe.empty()) continue;
        if (sNum  >= 0 && sNum  < static_cast<int>(r.size())) s.number = csvutil::toInt(r[sNum]);
        if (sTemp >= 0 && sTemp < static_cast<int>(r.size())) s.temp   = csvutil::toInt(r[sTemp]);
        if (sRate >= 0 && sRate < static_cast<int>(r.size())) s.rate   = csvutil::toInt(r[sRate]);
        if (sHold >= 0 && sHold < static_cast<int>(r.size())) s.hold   = csvutil::toInt(r[sHold]);
        if (s.temp <= 0) continue;
        steps_.push_back(s);
        out.steps.rows++;
    }

    return true;
}

bool RecipeImporter::validate(const std::string& path, bool createMissing,
                              RecipeImportReport& out) {
    out = RecipeImportReport();
    if (!loadAll(path, out)) return false;
    return process(false, RecipeDuplicate::Skip, createMissing, out);
}

bool RecipeImporter::run(const std::string& path, RecipeDuplicate dup,
                         bool createMissing, RecipeImportReport& out) {
    out = RecipeImportReport();
    if (!loadAll(path, out)) return false;
    return process(true, dup, createMissing, out);
}

bool RecipeImporter::process(bool write, RecipeDuplicate dup, bool createMissing,
                             RecipeImportReport& out) {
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
    std::map<std::string, int> coolIds = loadNameIds(db, "SELECT id, name FROM cooling");

    // Найти или (если разрешено) создать справочник по имени.
    // При проверке (write=false) новый справочник считается «появится».
    auto resolve = [&](std::map<std::string, int>& map, const std::string& name,
                       const char* insertSql) -> bool {
        if (name.empty()) return false;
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

    // Шаги из архива, сгруппированные по (материал, рецепт)
    std::map<std::string, std::vector<StepRow>> stepsByRecipe;
    for (const auto& s : steps_)
        stepsByRecipe[keyOf(s.material, s.recipe)].push_back(s);

    std::set<std::string> knownRecipes;
    for (const auto& r : recipes_) knownRecipes.insert(keyOf(r.material, r.name));

    // Шаги, для которых нет рецепта в архиве
    for (const auto& kv : stepsByRecipe) {
        if (knownRecipes.count(kv.first)) continue;
        out.steps.skipped += static_cast<int>(kv.second.size());
        const StepRow& s = kv.second.front();
        addProblem(out, wxString::Format(
            "Шаги рецепта «%s» (материал «%s», строки с %d): рецепта нет в recipes.csv",
            wxString::FromUTF8(s.recipe), wxString::FromUTF8(s.material), s.line));
    }

    for (const auto& r : recipes_) {
        if (r.material.empty() || r.mode.empty() || r.cooling.empty()) {
            out.recipes.skipped++;
            addProblem(out, wxString::Format(
                "Рецепт «%s» (строка %d) пропущен: не указан материал, режим или среда",
                wxString::FromUTF8(r.name), r.line));
            continue;
        }

        if (!resolve(matIds, r.material, "INSERT INTO materials (name) VALUES (?)")) {
            out.recipes.skipped++;
            addProblem(out, wxString::Format(
                "Рецепт «%s» (строка %d) пропущен: нет материала «%s»",
                wxString::FromUTF8(r.name), r.line, wxString::FromUTF8(r.material)));
            continue;
        }
        if (!resolve(modeIds, r.mode, "INSERT INTO modes (name) VALUES (?)")) {
            out.recipes.skipped++;
            addProblem(out, wxString::Format(
                "Рецепт «%s» (строка %d) пропущен: нет режима «%s»",
                wxString::FromUTF8(r.name), r.line, wxString::FromUTF8(r.mode)));
            continue;
        }
        if (!resolve(coolIds, r.cooling, "INSERT INTO cooling (name) VALUES (?)")) {
            out.recipes.skipped++;
            addProblem(out, wxString::Format(
                "Рецепт «%s» (строка %d) пропущен: нет среды «%s»",
                wxString::FromUTF8(r.name), r.line, wxString::FromUTF8(r.cooling)));
            continue;
        }

        const int matId  = matIds[r.material];
        const int modeId = modeIds[r.mode];
        const int coolId = coolIds[r.cooling];

        // Ищем существующий рецепт по (материал, название)
        int existingId = 0;
        int foundCount = 0;
        if (matId > 0) {
            Stmt q(db, "SELECT id FROM parts WHERE material_id=? AND name=?");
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
            out.recipes.skipped++;
            addProblem(out, wxString::Format(
                "Рецепт «%s» / «%s» (строка %d) пропущен: в базе несколько рецептов "
                "с таким названием и материалом — неоднозначно",
                wxString::FromUTF8(r.material), wxString::FromUTF8(r.name), r.line));
            continue;
        }

        if (foundCount == 1 && dup == RecipeDuplicate::Skip) {
            out.recipes.skipped++;
            continue;
        }

        if (!write) {
            if (foundCount == 1) out.recipes.updated++;
            else                 out.recipes.created++;
            continue;
        }

        int partId = 0;
        if (foundCount == 1) {
            // Обновление на месте: id не меняется, ссылки из карт целы.
            // Скрытость (hidden) не трогаем.
            Stmt s(db, "UPDATE parts SET mode_id=?, cooling_id=?, thickness=?, notes=?, "
                       "updated_at=datetime('now','localtime') WHERE id=?");
            s.i32(1, modeId);
            s.i32(2, coolId);
            if (r.thickness > 0.0) s.dbl(3, r.thickness); else s.null(3);
            s.text(4, r.notes);
            s.i32(5, existingId);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            partId = existingId;

            // Шаги заменяются целиком
            Stmt del(db, "DELETE FROM steps WHERE part_id=?");
            del.i32(1, partId);
            if (!del.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            out.recipes.updated++;
        } else {
            Stmt s(db, "INSERT INTO parts (name, material_id, mode_id, cooling_id, "
                       "thickness, notes) VALUES (?,?,?,?,?,?)");
            s.text(1, r.name);
            s.i32(2, matId);
            s.i32(3, modeId);
            s.i32(4, coolId);
            if (r.thickness > 0.0) s.dbl(5, r.thickness); else s.null(5);
            s.text(6, r.notes);
            if (!s.done()) {
                db_.exec("ROLLBACK");
                lastError_ = sqlite3_errmsg(db);
                return false;
            }
            partId = lastId(db);
            out.recipes.created++;
        }

        // Шаги
        auto it = stepsByRecipe.find(keyOf(r.material, r.name));
        if (it != stepsByRecipe.end()) {
            std::set<int> used;
            for (const auto& st : it->second) {
                if (st.number < 1 || st.number > 5 || used.count(st.number)) {
                    out.steps.skipped++;
                    continue;
                }
                used.insert(st.number);
                Stmt s(db, "INSERT INTO steps (part_id, number, temp, rate_min, hold_min) "
                           "VALUES (?,?,?,?,?)");
                s.i32(1, partId);
                s.i32(2, st.number);
                s.i32(3, st.temp);
                s.i32(4, std::max(0, st.rate));
                s.i32(5, std::max(0, st.hold));
                if (!s.done()) {
                    db_.exec("ROLLBACK");
                    lastError_ = sqlite3_errmsg(db);
                    return false;
                }
            }
        }
    }

    // Если у рецепта в архиве нет шагов — это не ошибка, просто пустые шаги

    if (write) {
        // Контрольная проверка ссылок до фиксации транзакции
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
