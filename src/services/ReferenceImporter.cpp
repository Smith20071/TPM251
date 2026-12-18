#include "services/ReferenceImporter.h"

#include <algorithm>
#include <map>
#include <memory>

#include <sqlite3.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include "services/CsvUtil.h"
#include "services/ArchiveUtil.h"
#include "utils/Logger.h"

// ============================================================
//  Вспомогательные обёртки над sqlite3
// ============================================================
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

int idByName(sqlite3* db, const char* sql, const std::string& name) {
    Stmt s(db, sql);
    if (!s.ok) return -1;
    s.text(1, name);
    if (sqlite3_step(s.st) == SQLITE_ROW) return sqlite3_column_int(s.st, 0);
    return -1;
}

int idBy3(sqlite3* db, const char* sql, int a, int b, int c) {
    Stmt s(db, sql);
    if (!s.ok) return -1;
    s.i32(1, a);
    s.i32(2, b);
    s.i32(3, c);
    if (sqlite3_step(s.st) == SQLITE_ROW) return sqlite3_column_int(s.st, 0);
    return -1;
}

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

void addFileNames(std::map<std::string, int>& m,
                  const std::vector<std::string>& names) {
    for (const auto& n : names)
        m.emplace(n, -1);   // -1 = «появится при импорте»
}

} // namespace

// ============================================================
//  Отчёт
// ============================================================
int RefImportReport::createdTotal() const {
    return materials.created + modes.created + cooling.created + templates.created +
           cards.created + points.created + zones.created;
}
int RefImportReport::updatedTotal() const {
    return materials.updated + modes.updated + cooling.updated + templates.updated +
           cards.updated + points.updated + zones.updated;
}
int RefImportReport::skippedTotal() const {
    return materials.skipped + modes.skipped + cooling.skipped + templates.skipped +
           steps.skipped + cards.skipped + points.skipped + zones.skipped;
}

// ============================================================
//  Имена файлов комплекта
// ============================================================
const std::vector<std::string>& ReferenceImporter::fileNames() {
    static const std::vector<std::string> names = {
        "materials.csv", "modes.csv", "cooling.csv", "templates.csv",
        "template_steps.csv", "cards.csv", "points.csv", "zones.csv"
    };
    return names;
}

ReferenceImporter::ReferenceImporter(Database& db)
    : db_(db)
{
}

void ReferenceImporter::addProblem(RefImportReport& out, const wxString& text) {
    if (out.problems.size() < 300) out.problems.push_back(text);
    out.errors++;
}

// ============================================================
//  Чтение комплекта
// ============================================================
bool ReferenceImporter::loadAll(const std::string& folder, RefImportReport& out) {
    materials_.clear();
    modes_.clear();
    coolings_.clear();
    tpls_.clear();
    steps_.clear();
    cards_.clear();
    points_.clear();
    zones_.clear();

    // Вход — папка или ZIP-архив с теми же файлами
    std::string dir = folder + "\\";
    archiveutil::TempDir tempArchive;
    {
        const wxString in = wxString::FromUTF8(folder.c_str());
        if (!wxFileName::DirExists(in)) {
            if (!wxFileName::FileExists(in)) {
                lastError_ = wxString("Не найдена папка или архив комплекта: " +
                                      in).utf8_string();
                addProblem(out, wxString::FromUTF8(lastError_));
                return false;
            }

            std::string err;
            if (!tempArchive.unpack(folder, err)) {
                lastError_ = wxString("Архив не распакован: " + wxString::FromUTF8(err))
                                 .utf8_string();
                addProblem(out, wxString::FromUTF8(lastError_));
                return false;
            }
            dir = tempArchive.path().utf8_string() + "\\";
        }
    }

    std::vector<std::string> header, cells, missing;

    // --- materials.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "materials.csv", header, rows, err)) {
            missing.push_back("materials.csv (" + err + ")");
        } else {
            const int cName  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
            const int cGost  = csvutil::findCol(header, {"гост"});
            const int cGroup = csvutil::findCol(header, {"группа"});
            const int cNote  = csvutil::findCol(header, {"примечание", "примечания"});
            if (cName < 0) {
                addProblem(out, "materials.csv: не найдена колонка «Материал»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    NamedRow n;
                    n.line = line;
                    n.name = (cName < (int)r.size()) ? r[cName] : "";
                    if (n.name.empty()) continue;
                    if (cGost  >= 0 && cGost  < (int)r.size()) n.gost  = r[cGost];
                    if (cGroup >= 0 && cGroup < (int)r.size()) n.group = r[cGroup];
                    if (cNote  >= 0 && cNote  < (int)r.size()) n.notes = r[cNote];
                    materials_.push_back(n);
                    out.materials.rows++;
                }
            }
        }
    }

    // --- modes.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "modes.csv", header, rows, err)) {
            missing.push_back("modes.csv (" + err + ")");
        } else {
            const int cName  = csvutil::findCol(header, {"режим", "операция", "режимоперация"});
            const int cExtra = csvutil::findCol(header, {"допвкладка", "вкладка", "дополнительнаявкладка"});
            const int cNote  = csvutil::findCol(header, {"примечание"});
            if (cName < 0) {
                addProblem(out, "modes.csv: не найдена колонка «Режим»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    NamedRow n;
                    n.line = line;
                    n.name = (cName < (int)r.size()) ? r[cName] : "";
                    if (n.name.empty()) continue;
                    if (cExtra >= 0 && cExtra < (int)r.size()) n.extraTab = csvutil::toInt(r[cExtra]);
                    if (cNote  >= 0 && cNote  < (int)r.size()) n.notes = r[cNote];
                    modes_.push_back(n);
                    out.modes.rows++;
                }
            }
        }
    }

    // --- cooling.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "cooling.csv", header, rows, err)) {
            missing.push_back("cooling.csv (" + err + ")");
        } else {
            const int cName = csvutil::findCol(header, {"среда", "средаохлаждения"});
            if (cName < 0) {
                addProblem(out, "cooling.csv: не найдена колонка «Среда»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    NamedRow n;
                    n.line = line;
                    n.name = (cName < (int)r.size()) ? r[cName] : "";
                    if (n.name.empty()) continue;
                    coolings_.push_back(n);
                    out.cooling.rows++;
                }
            }
        }
    }

    // --- templates.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "templates.csv", header, rows, err)) {
            missing.push_back("templates.csv (" + err + ")");
        } else {
            const int cName = csvutil::findCol(header, {"шаблон", "имяшаблона"});
            const int cMat  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
            const int cMode = csvutil::findCol(header, {"режим", "операция"});
            const int cCool = csvutil::findCol(header, {"среда", "средаохлаждения"});
            const int cMin  = csvutil::findCol(header, {"hrcмин", "твердостьмин"});
            const int cMax  = csvutil::findCol(header, {"hrcмакс", "твердостьмакс"});
            const int cSign = csvutil::findCol(header, {"признактвёрдости", "признактвердости",
                                                        "признак", "твердостьпризнак"});
            const int cNote = csvutil::findCol(header, {"примечание"});
            if (cName < 0 || cMat < 0 || cMode < 0 || cCool < 0) {
                addProblem(out, "templates.csv: нужны колонки «Шаблон», «Материал», «Режим», «Среда»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    Tpl t;
                    t.line = line;
                    t.name     = (cName < (int)r.size()) ? r[cName] : "";
                    t.material = (cMat  < (int)r.size()) ? r[cMat]  : "";
                    t.mode     = (cMode < (int)r.size()) ? r[cMode] : "";
                    t.cooling  = (cCool < (int)r.size()) ? r[cCool] : "";
                    if (cMin  >= 0 && cMin  < (int)r.size()) t.hardMin = csvutil::toInt(r[cMin]);
                    if (cMax  >= 0 && cMax  < (int)r.size()) t.hardMax = csvutil::toInt(r[cMax]);
                    if (cSign >= 0 && cSign < (int)r.size()) t.sign    = r[cSign];
                    if (cNote >= 0 && cNote < (int)r.size()) t.notes   = r[cNote];
                    if (t.name.empty()) continue;
                    tpls_.push_back(t);
                    out.templates.rows++;
                }
            }
        }
    }

    // --- template_steps.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "template_steps.csv", header, rows, err)) {
            missing.push_back("template_steps.csv (" + err + ")");
        } else {
            const int cTpl  = csvutil::findCol(header, {"шаблон"});
            const int cNum  = csvutil::findCol(header, {"шаг", "номершага", "шага"});
            const int cTemp = csvutil::findCol(header, {"температураc", "температура", "t"});
            const int cMinR = csvutil::findCol(header, {"минвыход", "минвыходмин"});
            const int cCoR  = csvutil::findCol(header, {"коэфвыхода", "коэфвыходаминмм",
                                                        "коэфвыходамнмм"});
            const int cMinH = csvutil::findCol(header, {"минвыдержка", "минвыдержкамин"});
            const int cCoH  = csvutil::findCol(header, {"коэфвыдержкиминмм",
                                                        "коэфвыдержкимнмм"});
            if (cTpl < 0 || cTemp < 0) {
                addProblem(out, "template_steps.csv: нужны колонки «Шаблон» и «Температура»");
            } else {
                int line = 1;
                int autoNum = 0;
                std::string prev;
                for (const auto& r : rows) {
                    ++line;
                    StepRow s;
                    s.line = line;
                    s.tpl   = (cTpl  < (int)r.size()) ? r[cTpl] : "";
                    if (s.tpl.empty()) continue;
                    if (s.tpl != prev) { autoNum = 0; prev = s.tpl; }
                    ++autoNum;
                    s.number  = (cNum  >= 0 && cNum  < (int)r.size() && !r[cNum].empty())
                                ? csvutil::toInt(r[cNum]) : autoNum;
                    s.temp    = (cTemp < (int)r.size()) ? csvutil::toInt(r[cTemp]) : 0;
                    s.minRate = (cMinR >= 0 && cMinR < (int)r.size()) ? csvutil::toInt(r[cMinR]) : 0;
                    s.cRate   = (cCoR  >= 0 && cCoR  < (int)r.size()) ? csvutil::toDouble(r[cCoR]) : 0.0;
                    s.minHold = (cMinH >= 0 && cMinH < (int)r.size()) ? csvutil::toInt(r[cMinH]) : 0;
                    s.cHold   = (cCoH  >= 0 && cCoH  < (int)r.size()) ? csvutil::toDouble(r[cCoH]) : 0.0;
                    if (s.temp <= 0) continue;
                    steps_.push_back(s);
                    out.steps.rows++;
                }
            }
        }
    }

    // --- cards.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "cards.csv", header, rows, err)) {
            missing.push_back("cards.csv (" + err + ")");
        } else {
            const int cName = csvutil::findCol(header, {"названиекарты", "карта", "название"});
            const int cMat  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
            const int cMin  = csvutil::findCol(header, {"hrcмин", "твердостьмин"});
            const int cMax  = csvutil::findCol(header, {"hrcмакс", "твердостьмакс"});
            // Новые имена колонок — как в форме шаблона. Старые имена
            // («Признак цели», «Переход») продолжаем читать для совместимости.
            const int cNote = csvutil::findCol(header, {"примечание", "примечания"});
            const int cSign = csvutil::findCol(header, {"признакцели", "признак"});
            const int cPurpose = csvutil::findCol(header, {"назначение"});
            const int cTr   = csvutil::findCol(header, {"переход"});
            const int cS1   = csvutil::findCol(header, {"шаг1"});
            const int cS2   = csvutil::findCol(header, {"шаг2"});
            const int cS3   = csvutil::findCol(header, {"шаг3"});
            if (cName < 0 || cMat < 0 || cS1 < 0) {
                addProblem(out, "cards.csv: нужны колонки «Название карты», «Материал», «Шаг 1»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    CardRow c;
                    c.line = line;
                    c.name     = (cName < (int)r.size()) ? r[cName] : "";
                    c.material = (cMat  < (int)r.size()) ? r[cMat]  : "";
                    if (c.name.empty() || c.material.empty()) continue;
                    if (cMin  >= 0 && cMin  < (int)r.size()) c.hardMin = csvutil::toInt(r[cMin]);
                    if (cMax  >= 0 && cMax  < (int)r.size()) c.hardMax = csvutil::toInt(r[cMax]);
                    if (cNote >= 0 && cNote < (int)r.size()) c.notes = r[cNote];
                    if (c.notes.empty() && cSign >= 0 && cSign < (int)r.size())
                        c.notes = r[cSign];
                    if (cPurpose >= 0 && cPurpose < (int)r.size())
                        c.purpose = r[cPurpose];
                    if (c.purpose.empty() && cTr >= 0 && cTr < (int)r.size())
                        c.purpose = r[cTr];
                    for (int idx : {cS1, cS2, cS3})
                        if (idx >= 0 && idx < (int)r.size() && !r[idx].empty())
                            c.ops.push_back(r[idx]);
                    cards_.push_back(c);
                    out.cards.rows++;
                }
            }
        }
    }

    // --- points.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "points.csv", header, rows, err)) {
            missing.push_back("points.csv (" + err + ")");
        } else {
            const int cMat  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
            const int cMode = csvutil::findCol(header, {"режим", "операция"});
            const int cTemp = csvutil::findCol(header, {"температураc", "температура", "t"});
            const int cHrc  = csvutil::findCol(header, {"hrc", "hrcрасч", "твердость"});
            const int cMin  = csvutil::findCol(header, {"hrcмин"});
            const int cMax  = csvutil::findCol(header, {"hrcмакс"});
            const int cHold = csvutil::findCol(header, {"выдержкач", "выдержка"});
            const int cSec  = csvutil::findCol(header, {"сечениемм", "сечение"});
            const int cQu   = csvutil::findCol(header, {"средазакалки", "средазакалкиусловияточки"});
            const int cSrc  = csvutil::findCol(header, {"источник"});
            const int cSt   = csvutil::findCol(header, {"статус", "status"});
            const int cNote = csvutil::findCol(header, {"примечание"});
            if (cMat < 0 || cMode < 0 || cTemp < 0) {
                addProblem(out, "points.csv: нужны колонки «Материал», «Режим», «Температура»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    PointRow p;
                    p.line     = line;
                    p.material = (cMat  < (int)r.size()) ? r[cMat]  : "";
                    p.mode     = (cMode < (int)r.size()) ? r[cMode] : "";
                    p.temp     = (cTemp < (int)r.size()) ? csvutil::toInt(r[cTemp]) : 0;
                    if (p.material.empty() || p.mode.empty() || p.temp <= 0) continue;
                    if (cHrc  >= 0 && cHrc  < (int)r.size()) p.hrc     = csvutil::toDouble(r[cHrc]);
                    if (cMin  >= 0 && cMin  < (int)r.size()) p.hardMin = csvutil::toInt(r[cMin]);
                    if (cMax  >= 0 && cMax  < (int)r.size()) p.hardMax = csvutil::toInt(r[cMax]);
                    if (cHold >= 0 && cHold < (int)r.size()) p.hold    = csvutil::toDouble(r[cHold]);
                    if (cSec  >= 0 && cSec  < (int)r.size()) p.section = csvutil::toInt(r[cSec]);
                    if (cQu   >= 0 && cQu   < (int)r.size()) p.quench  = r[cQu];
                    if (cSrc  >= 0 && cSrc  < (int)r.size()) p.source  = r[cSrc];
                    if (cSt   >= 0 && cSt   < (int)r.size()) p.status  = r[cSt];
                    if (cNote >= 0 && cNote < (int)r.size()) p.notes   = r[cNote];
                    points_.push_back(p);
                    out.points.rows++;
                }
            }
        }
    }

    // --- zones.csv ---
    {
        std::string err;
        std::vector<std::vector<std::string>> rows;
        if (!csvutil::loadTable(dir + "zones.csv", header, rows, err)) {
            missing.push_back("zones.csv (" + err + ")");
        } else {
            const int cMat  = csvutil::findCol(header, {"материал", "марка", "маркастали"});
            const int cMode = csvutil::findCol(header, {"режим", "операция"});
            const int cFrom = csvutil::findCol(header, {"температураот", "от", "tот"});
            const int cTo   = csvutil::findCol(header, {"температурадо", "до", "tдо"});
            const int cKind = csvutil::findCol(header, {"тип"});
            const int cAct  = csvutil::findCol(header, {"текстоператору", "действие"});
            const int cTr   = csvutil::findCol(header, {"достоверность"});
            const int cSrc  = csvutil::findCol(header, {"источник"});
            const int cNote = csvutil::findCol(header, {"примечание"});
            if (cMat < 0 || cFrom < 0 || cTo < 0) {
                addProblem(out, "zones.csv: нужны колонки «Материал», «Температура от», «Температура до»");
            } else {
                int line = 1;
                for (const auto& r : rows) {
                    ++line;
                    ZoneRow z;
                    z.line = line;
                    z.material = (cMat  < (int)r.size()) ? r[cMat]  : "";
                    if (cMode >= 0 && cMode < (int)r.size()) z.mode = r[cMode];
                    z.tFrom    = (cFrom < (int)r.size()) ? csvutil::toInt(r[cFrom]) : 0;
                    z.tTo      = (cTo   < (int)r.size()) ? csvutil::toInt(r[cTo])   : 0;
                    if (z.material.empty() || z.tFrom <= 0 || z.tTo <= 0) continue;
                    if (cKind >= 0 && cKind < (int)r.size()) z.kind   = r[cKind];
                    if (cAct  >= 0 && cAct  < (int)r.size()) z.action = r[cAct];
                    if (cTr   >= 0 && cTr   < (int)r.size()) z.trust  = r[cTr];
                    if (cSrc  >= 0 && cSrc  < (int)r.size()) z.source = r[cSrc];
                    if (cNote >= 0 && cNote < (int)r.size()) z.notes  = r[cNote];
                    zones_.push_back(z);
                    out.zones.rows++;
                }
            }
        }
    }

    if (!missing.empty()) {
        for (const auto& m : missing) {
            const wxString msg = wxString("В папке комплекта не найден или не читается файл: ") +
                                 wxString::FromUTF8(m);
            lastError_ = msg.utf8_string();
            addProblem(out, msg);
        }
        Logger::error(wxString::FromUTF8(lastError_));
        return false;
    }
    return true;
}

// ============================================================
//  Проверка / импорт
// ============================================================
bool ReferenceImporter::validate(const std::string& folder, RefImportReport& out) {
    out = RefImportReport();
    if (!loadAll(folder, out)) return false;
    return process(false, RefDuplicate::Skip, out);
}

bool ReferenceImporter::run(const std::string& folder, RefDuplicate dup, RefImportReport& out) {
    out = RefImportReport();
    if (!loadAll(folder, out)) return false;
    return process(true, dup, out);
}

bool ReferenceImporter::process(bool write, RefDuplicate dup, RefImportReport& out) {
    sqlite3* db = db_.handle();
    if (!db) {
        lastError_ = wxString("база не открыта").utf8_string();
        return false;
    }

    // ---------- 1. Справочники ----------
    if (write) {
        if (!db_.exec("BEGIN")) { lastError_ = db_.lastError(); return false; }

        for (const auto& m : materials_) {
            int id = idByName(db, "SELECT id FROM materials WHERE name=?", m.name);
            if (id > 0) {
                if (dup == RefDuplicate::Overwrite) {
                    Stmt s(db, "UPDATE materials SET gost=?, group_name=? WHERE id=?");
                    s.text(1, m.gost); s.text(2, m.group); s.i32(3, id);
                    if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
                    out.materials.updated++;
                } else {
                    out.materials.skipped++;
                }
                continue;
            }
            Stmt s(db, "INSERT INTO materials (name, gost, group_name, notes) VALUES (?,?,?,?)");
            s.text(1, m.name); s.text(2, m.gost); s.text(3, m.group); s.text(4, m.notes);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.materials.created++;
        }

        for (const auto& m : modes_) {
            int id = idByName(db, "SELECT id FROM modes WHERE name=?", m.name);
            if (id > 0) {
                if (dup == RefDuplicate::Overwrite) {
                    Stmt s(db, "UPDATE modes SET extra_tab=? WHERE id=?");
                    s.i32(1, m.extraTab); s.i32(2, id);
                    if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
                    out.modes.updated++;
                } else {
                    out.modes.skipped++;
                }
                continue;
            }
            Stmt s(db, "INSERT INTO modes (name, extra_tab, notes) VALUES (?,?,?)");
            s.text(1, m.name); s.i32(2, m.extraTab); s.text(3, m.notes);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.modes.created++;
        }

        for (const auto& c : coolings_) {
            int id = idByName(db, "SELECT id FROM cooling WHERE name=?", c.name);
            if (id > 0) { out.cooling.skipped++; continue; }
            Stmt s(db, "INSERT INTO cooling (name, notes) VALUES (?,?)");
            s.text(1, c.name); s.text(2, c.notes);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.cooling.created++;
        }
    } else {
        out.materials.created = static_cast<int>(materials_.size());
        out.modes.created     = static_cast<int>(modes_.size());
        out.cooling.created   = static_cast<int>(coolings_.size());
    }

    // ---------- карты имён ----------
    std::map<std::string, int> matIds  = loadNameIds(db, "SELECT id, name FROM materials");
    std::map<std::string, int> modeIds = loadNameIds(db, "SELECT id, name FROM modes");
    std::map<std::string, int> coolIds = loadNameIds(db, "SELECT id, name FROM cooling");
    std::map<std::string, int> tplIds  = loadNameIds(db, "SELECT id, name FROM defaults");

    if (!write) {
        std::vector<std::string> names;
        for (const auto& m : materials_) names.push_back(m.name);
        addFileNames(matIds, names);
        names.clear();
        for (const auto& m : modes_) names.push_back(m.name);
        addFileNames(modeIds, names);
        names.clear();
        for (const auto& c : coolings_) names.push_back(c.name);
        addFileNames(coolIds, names);
        names.clear();
        for (const auto& t : tpls_) names.push_back(t.name);
        addFileNames(tplIds, names);
    }

    auto known = [](const std::map<std::string, int>& m, const std::string& key) {
        return m.find(key) != m.end();
    };

    // ---------- 2. Шаблоны ----------
    for (const auto& t : tpls_) {
        if (!known(matIds, t.material) || !known(modeIds, t.mode) || !known(coolIds, t.cooling)) {
            out.templates.skipped++;
            wxString reason;
            if (!known(matIds, t.material))
                reason += "марка «" + wxString::FromUTF8(t.material) + "»; ";
            if (!known(modeIds, t.mode))
                reason += "режим «" + wxString::FromUTF8(t.mode) + "»; ";
            if (!known(coolIds, t.cooling))
                reason += "среда «" + wxString::FromUTF8(t.cooling) + "»";
            addProblem(out, wxString::Format(
                "Шаблон «%s» (строка %d) пропущен: не найдено %s",
                wxString::FromUTF8(t.name), t.line, reason));
            continue;
        }

        if (!write) {
            out.templates.created++;
            continue;
        }

        const int mid  = matIds[t.material];
        const int modid = modeIds[t.mode];
        const int cid  = coolIds[t.cooling];

        int id = tplIds.count(t.name) ? tplIds[t.name] : -1;

        if (id > 0) {
            if (dup == RefDuplicate::Skip) { out.templates.skipped++; continue; }
            Stmt s(db, "UPDATE defaults SET material_id=?, mode_id=?, cooling_id=?, "
                       "hard_min=?, hard_max=?, hard_sign=?, notes=? WHERE id=?");
            s.i32(1, mid); s.i32(2, modid); s.i32(3, cid);
            s.i32(4, t.hardMin); s.i32(5, t.hardMax); s.text(6, t.sign); s.text(7, t.notes);
            s.i32(8, id);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.templates.updated++;
            Stmt del(db, "DELETE FROM default_steps WHERE default_id=?");
            del.i32(1, id);
            if (!del.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
        } else {
            Stmt s(db, "INSERT INTO defaults (name, material_id, mode_id, cooling_id, "
                       "hard_min, hard_max, hard_sign, notes) VALUES (?,?,?,?,?,?,?,?)");
            s.text(1, t.name); s.i32(2, mid); s.i32(3, modid); s.i32(4, cid);
            s.i32(5, t.hardMin); s.i32(6, t.hardMax); s.text(7, t.sign); s.text(8, t.notes);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            id = lastId(db);
            tplIds[t.name] = id;
            out.templates.created++;
        }

        // шаги этого шаблона
        int number = 0;
        for (const auto& st : steps_) {
            if (st.tpl != t.name) continue;
            ++number;
            Stmt s(db, "INSERT INTO default_steps (default_id, number, temp, min_rate, "
                       "coeff_rate, min_hold, coeff_hold) VALUES (?,?,?,?,?,?,?)");
            s.i32(1, id);
            s.i32(2, (st.number >= 1 && st.number <= 5) ? st.number : number);
            s.i32(3, st.temp);
            s.i32(4, st.minRate);
            s.dbl(5, st.cRate);
            s.i32(6, st.minHold);
            s.dbl(7, st.cHold);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
        }
    }

    // шаги для шаблонов, которых нет в templates.csv
    if (!write) {
        for (const auto& st : steps_)
            if (!known(tplIds, st.tpl)) out.steps.skipped++;
    }

    // ---------- 3. Карты ----------
    std::map<std::pair<int, std::string>, int> routeIds;
    if (write) {
        Stmt s(db, "SELECT material_id, name, id FROM default_routes");
        if (s.ok) {
            while (sqlite3_step(s.st) == SQLITE_ROW) {
                const unsigned char* n = sqlite3_column_text(s.st, 1);
                routeIds[{sqlite3_column_int(s.st, 0),
                          n ? reinterpret_cast<const char*>(n) : ""}] = sqlite3_column_int(s.st, 2);
            }
        }
    }

    for (const auto& c : cards_) {
        bool okCard = known(matIds, c.material) && !c.ops.empty();
        for (const auto& op : c.ops)
            if (!known(tplIds, op)) okCard = false;

        if (!okCard) {
            out.cards.skipped++;
            addProblem(out, wxString::Format(
                "Карта «%s» (%d) пропущена: %s",
                wxString::FromUTF8(c.name), c.line,
                !known(matIds, c.material)
                    ? wxString("не найдена марка «" + wxString::FromUTF8(c.material) + "»")
                    : wxString("не найден один из шаблонов операции")));
            continue;
        }

        if (!write) { out.cards.created++; continue; }

        const int mid = matIds[c.material];
        const int op1 = c.ops.size() > 0 ? tplIds[c.ops[0]] : -1;
        const int op2 = c.ops.size() > 1 ? tplIds[c.ops[1]] : -1;
        const int op3 = c.ops.size() > 2 ? tplIds[c.ops[2]] : -1;

        auto key = std::make_pair(mid, c.name);
        auto it = routeIds.find(key);

        if (it != routeIds.end()) {
            if (dup == RefDuplicate::Skip) { out.cards.skipped++; continue; }
            Stmt s(db, "UPDATE default_routes SET hard_min=?, hard_max=?, op1_id=?, op2_id=?, "
                       "op3_id=?, purpose=?, notes=? WHERE id=?");
            s.i32(1, c.hardMin); s.i32(2, c.hardMax); s.i32(3, op1);
            if (op2 > 0) s.i32(4, op2); else s.null(4);
            if (op3 > 0) s.i32(5, op3); else s.null(5);
            s.text(6, c.purpose); s.text(7, c.notes); s.i32(8, it->second);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.cards.updated++;
        } else {
            Stmt s(db, "INSERT INTO default_routes (name, material_id, hard_min, hard_max, "
                       "op1_id, op2_id, op3_id, purpose, notes) VALUES (?,?,?,?,?,?,?,?,?)");
            s.text(1, c.name); s.i32(2, mid); s.i32(3, c.hardMin); s.i32(4, c.hardMax);
            s.i32(5, op1);
            if (op2 > 0) s.i32(6, op2); else s.null(6);
            if (op3 > 0) s.i32(7, op3); else s.null(7);
            s.text(8, c.purpose); s.text(9, c.notes);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.cards.created++;
        }
    }

    // ---------- 4. Точки отпуска ----------
    for (const auto& p : points_) {
        if (!known(matIds, p.material) || !known(modeIds, p.mode)) {
            out.points.skipped++;
            addProblem(out, wxString::Format(
                "Точка %s / %s / %d °C (строка %d) пропущена: %s",
                wxString::FromUTF8(p.material), wxString::FromUTF8(p.mode), p.temp, p.line,
                !known(matIds, p.material) ? wxString("нет марки")
                                           : wxString("нет режима")));
            continue;
        }
        if (!write) { out.points.created++; continue; }

        const int mid   = matIds[p.material];
        const int modid = modeIds[p.mode];

        int id = idBy3(db, "SELECT id FROM curves WHERE material_id=? AND mode_id=? AND temp=?",
                       mid, modid, p.temp);

        if (id > 0) {
            if (dup == RefDuplicate::Skip) { out.points.skipped++; continue; }
            Stmt s(db, "UPDATE curves SET hardness=?, hard_min=?, hard_max=?, hold_h=?, "
                       "section_mm=?, quench=?, src_name=?, status=?, notes=? WHERE id=?");
            s.dbl(1, p.hrc); s.i32(2, p.hardMin); s.i32(3, p.hardMax);
            s.dbl(4, p.hold); s.i32(5, p.section); s.text(6, p.quench);
            s.text(7, p.source); s.text(8, p.status.empty() ? "active" : p.status);
            s.text(9, p.notes); s.i32(10, id);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.points.updated++;
        } else {
            Stmt s(db, "INSERT INTO curves (material_id, mode_id, temp, hardness, hard_min, "
                       "hard_max, hold_h, section_mm, quench, src, src_name, status, notes) "
                       "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)");
            s.i32(1, mid); s.i32(2, modid); s.i32(3, p.temp); s.dbl(4, p.hrc);
            s.i32(5, p.hardMin); s.i32(6, p.hardMax); s.dbl(7, p.hold);
            s.i32(8, p.section); s.text(9, p.quench); s.i32(10, 0);
            s.text(11, p.source); s.text(12, p.status.empty() ? "active" : p.status);
            s.text(13, p.notes);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.points.created++;
        }
    }

    // ---------- 5. Предупреждения ----------
    for (const auto& z : zones_) {
        if (!known(matIds, z.material)) {
            out.zones.skipped++;
            addProblem(out, wxString::Format(
                "Предупреждение %s / %d-%d °C (строка %d) пропущено: нет марки",
                wxString::FromUTF8(z.material), z.tFrom, z.tTo, z.line));
            continue;
        }
        int modid = 0;
        if (!z.mode.empty()) {
            auto mit = modeIds.find(z.mode);
            if (mit == modeIds.end()) {
                out.zones.skipped++;
                addProblem(out, wxString::Format(
                    "Предупреждение %s / %s / %d-%d °C (строка %d) пропущено: нет режима",
                    wxString::FromUTF8(z.material), wxString::FromUTF8(z.mode),
                    z.tFrom, z.tTo, z.line));
                continue;
            }
            modid = mit->second;
        }

        if (!write) { out.zones.created++; continue; }

        const int mid = matIds[z.material];
        int id = idBy3(db, "SELECT id FROM exclusions WHERE material_id=? AND temp_from=? AND temp_to=?",
                       mid, z.tFrom, z.tTo);

        if (id > 0) {
            if (dup == RefDuplicate::Skip) { out.zones.skipped++; continue; }
            Stmt s(db, "UPDATE exclusions SET mode_id=?, kind=?, warning=?, trust=?, source=? WHERE id=?");
            if (modid > 0) s.i32(1, modid); else s.null(1);
            s.text(2, z.kind); s.text(3, z.action); s.text(4, z.trust);
            s.text(5, z.source); s.i32(6, id);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.zones.updated++;
        } else {
            Stmt s(db, "INSERT INTO exclusions (material_id, mode_id, temp_from, temp_to, "
                       "kind, warning, trust, source) VALUES (?,?,?,?,?,?,?,?)");
            s.i32(1, mid);
            if (modid > 0) s.i32(2, modid); else s.null(2);
            s.i32(3, z.tFrom); s.i32(4, z.tTo);
            s.text(5, z.kind); s.text(6, z.action); s.text(7, z.trust); s.text(8, z.source);
            if (!s.done()) { db_.exec("ROLLBACK"); lastError_ = sqlite3_errmsg(db); return false; }
            out.zones.created++;
        }
    }

    if (write) {
        if (!db_.exec("COMMIT")) {
            db_.exec("ROLLBACK");
            lastError_ = db_.lastError();
            return false;
        }
    }

    out.ok = (out.errors == 0);
    return true;
}
