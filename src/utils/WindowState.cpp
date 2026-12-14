#include "utils/WindowState.h"
#include "data/Database.h"
#include <wx/display.h>
#include <algorithm>
#include <sqlite3.h>

namespace {

Database* g_db = nullptr;

// Заголовок окна (полоса сверху) должен попадать в один из мониторов,
// иначе окно не вернуть мышью.
bool headerVisible(const wxRect& r) {
    const wxRect head(r.x, r.y, r.width, std::min(r.height, 40));
    for (unsigned int i = 0; i < wxDisplay::GetCount(); ++i)
        if (wxDisplay(i).GetClientArea().Intersects(head)) return true;
    return false;
}

wxRect workAreaFor(const wxPoint& pt) {
    const int idx = wxDisplay::GetFromPoint(pt);
    if (idx != wxNOT_FOUND) return wxDisplay(static_cast<unsigned>(idx)).GetClientArea();
    return wxDisplay(0u).GetClientArea();
}

// Окно не должно быть больше экрана (перенесли базу с 4K на 1366)
// и не должно стать меньше своего минимального размера.
wxSize clampSize(const wxSize& want, const wxRect& area, const wxSize& minSize) {
    const int maxW = std::max(240, area.width * 95 / 100);
    const int maxH = std::max(180, area.height * 95 / 100);

    int w = std::min(want.x, maxW);
    int h = std::min(want.y, maxH);

    if (minSize.IsFullySpecified()) {
        w = std::max(w, minSize.x);
        h = std::max(h, minSize.y);
    }
    return wxSize(w, h);
}

bool loadRect(const wxString& name, wxRect& out) {
    if (!g_db || !g_db->isOpen()) return false;

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(g_db->handle(),
            "SELECT x, y, width, height FROM window_sizes WHERE name = ?",
            -1, &st, nullptr) != SQLITE_OK)
        return false;

    const std::string key = name.utf8_string();
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out.x      = sqlite3_column_int(st, 0);
        out.y      = sqlite3_column_int(st, 1);
        out.width  = sqlite3_column_int(st, 2);
        out.height = sqlite3_column_int(st, 3);
        ok = out.width > 100 && out.height > 100;
    }
    sqlite3_finalize(st);
    return ok;
}

void saveRect(const wxString& name, const wxRect& r) {
    if (!g_db || !g_db->isOpen()) return;

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(g_db->handle(),
            "INSERT OR REPLACE INTO window_sizes"
            " (name, x, y, width, height, updated_at)"
            " VALUES (?, ?, ?, ?, ?, datetime('now'))",
            -1, &st, nullptr) != SQLITE_OK)
        return;

    const std::string key = name.utf8_string();
    sqlite3_bind_text(st, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, r.x);
    sqlite3_bind_int(st, 3, r.y);
    sqlite3_bind_int(st, 4, r.width);
    sqlite3_bind_int(st, 5, r.height);
    sqlite3_step(st);
    sqlite3_finalize(st);
}

} // namespace

void WindowState::init(Database* db) {
    g_db = db;
}

void WindowState::attach(wxTopLevelWindow* win,
                         const wxString& name,
                         const wxSize& defSize,
                         const wxSize& minSize) {
    if (!win) return;

    if (minSize.IsFullySpecified())
        win->SetMinSize(minSize);

    // Размер и положение записываем при любом закрытии окна, в том числе
    // модального через EndModal: wxEVT_DESTROY приходит при разрушении.
    win->Bind(wxEVT_DESTROY, [win, name](wxWindowDestroyEvent& event) {
        const wxRect r = win->GetRect();
        if (r.width > 100 && r.height > 100)
            saveRect(name, r);
        event.Skip();
    });

    // Для главного окна: закрытие может не дойти до разрушения
    // (например, при выходе из трея), сохраняем и здесь
    win->Bind(wxEVT_CLOSE_WINDOW, [win, name](wxCloseEvent& event) {
        const wxRect r = win->GetRect();
        if (r.width > 100 && r.height > 100)
            saveRect(name, r);
        event.Skip();
    });

    wxRect saved;
    if (!loadRect(name, saved)) {
        // Окно открывают впервые
        win->SetSize(defSize);
        win->CentreOnParent();
        return;
    }

    const wxRect area = workAreaFor(wxPoint(saved.x, saved.y));
    const wxSize size = clampSize(wxSize(saved.width, saved.height), area, minSize);
    win->SetSize(size);

    // Положение — только если окно действительно видно на текущих экранах
    if (saved.x >= 0 && saved.y >= 0 &&
        headerVisible(wxRect(saved.x, saved.y, size.x, size.y))) {
        win->Move(wxPoint(saved.x, saved.y));
    } else {
        win->CentreOnParent();
    }
}
