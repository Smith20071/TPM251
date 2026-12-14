#include "utils/NotesMarkup.h"
#include <wx/textctrl.h>

#ifdef __WXMSW__
// Порядок важен: winsock2.h должен идти до windows.h, но здесь winsock
// не нужен, поэтому подключаем только shellapi (он тянет windows.h).
#include <wx/msw/wrapwin.h>
#include <shellapi.h>
#endif

namespace {

wxString escapeHtml(const wxString& s) {
    wxString e = s;
    e.Replace("&",  "&amp;");
    e.Replace("<",  "&lt;");
    e.Replace(">",  "&gt;");
    e.Replace("\"", "&quot;");
    return e;
}

// Разобрать разметку [Подпись](Адрес) или [Подпись](<Адрес>), начиная с '['.
// Возвращает true и позицию сразу после ')' — если разметка корректна.
// Всё, что не разобралось, остаётся обычным текстом.
bool parseAt(const wxString& s, size_t pos, NoteLink& out, size_t& end) {
    const size_t len = s.length();
    if (pos >= len || s[pos] != '[') return false;

    const size_t closeTitle = s.find(']', pos + 1);
    if (closeTitle == wxString::npos) return false;
    if (closeTitle + 1 >= len || s[closeTitle + 1] != '(') return false;

    const size_t addrStart = closeTitle + 2;
    if (addrStart >= len) return false;

    wxString address;
    size_t addrEnd = 0;

    if (s[addrStart] == '<') {
        // Адрес в угловых скобках: внутри могут быть пробелы и скобки
        const size_t gt = s.find('>', addrStart + 1);
        if (gt == wxString::npos) return false;
        address = s.Mid(addrStart + 1, gt - addrStart - 1);
        if (gt + 1 >= len || s[gt + 1] != ')') return false;
        addrEnd = gt + 2;
    } else {
        const size_t rp = s.find(')', addrStart);
        if (rp == wxString::npos) return false;
        address = s.Mid(addrStart, rp - addrStart);
        addrEnd = rp + 1;
    }

    if (address.IsEmpty()) return false;

    out.title   = s.Mid(pos + 1, closeTitle - pos - 1);
    out.address = address;
    end = addrEnd;
    return true;
}

} // namespace

namespace NotesMarkup {

std::vector<NoteLink> links(const wxString& text) {
    std::vector<NoteLink> result;
    for (size_t i = 0; i < text.length(); ) {
        if (text[i] == '[') {
            NoteLink link;
            size_t end = 0;
            if (parseAt(text, i, link, end)) {
                result.push_back(link);
                i = end;
                continue;
            }
        }
        ++i;
    }
    return result;
}

wxString plainText(const wxString& text) {
    wxString out;
    out.reserve(text.length());

    for (size_t i = 0; i < text.length(); ) {
        if (text[i] == '[') {
            NoteLink link;
            size_t end = 0;
            if (parseAt(text, i, link, end)) {
                out += link.title.IsEmpty() ? link.address : link.title;
                i = end;
                continue;
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

wxString toHtml(const wxString& text, std::vector<wxString>& addresses) {
    wxString html;
    html.reserve(text.length() * 2 + 64);

    for (size_t i = 0; i < text.length(); ) {
        if (text[i] == '[') {
            NoteLink link;
            size_t end = 0;
            if (parseAt(text, i, link, end)) {
                const int index = static_cast<int>(addresses.size());
                addresses.push_back(link.address);

                const wxString title = link.title.IsEmpty() ? link.address : link.title;
                html += "<a href=\"hc:";
                html += wxString::Format("%d", index);
                html += "\" title=\"" + escapeHtml(link.address) + "\">";
                html += escapeHtml(title);
                html += "</a>";
                i = end;
                continue;
            }
        }

        if (text[i] == '\n') {
            html += "<br>\n";
            ++i;
            continue;
        }

        // Обычный текст копим куском, чтобы не экранировать по символу
        size_t stop = i;
        while (stop < text.length() && text[stop] != '[' && text[stop] != '\n')
            ++stop;
        html += escapeHtml(text.Mid(i, stop - i));
        i = stop;
    }
    return html;
}

wxString makeMarkup(const wxString& title, const wxString& address) {
    wxString a = address;
    a.Trim().Trim(false);

    wxString t = title;
    t.Trim().Trim(false);
    if (t.IsEmpty()) t = a;

    // Символы разметки внутри подписи сломали бы разбор — заменяем
    t.Replace("[", "(");
    t.Replace("]", ")");

    if (a.Contains(" ") || a.Contains("(") || a.Contains(")"))
        a = "<" + a + ">";

    return "[" + t + "](" + a + ")";
}

void insertAtCaret(wxTextCtrl* ctrl, const wxString& title, const wxString& address) {
    if (!ctrl) return;

    const wxString markup = makeMarkup(title, address);

    long from = 0, to = 0;
    ctrl->GetSelection(&from, &to);
    if (from < 0) from = ctrl->GetInsertionPoint();
    if (to < 0 || to < from) to = from;

    ctrl->Replace(from, to, markup);

    // Выделяем вставленное: сразу видно, что именно добавилось
    const long end = ctrl->GetInsertionPoint();
    ctrl->SetSelection(end - static_cast<long>(markup.length()), end);
    ctrl->SetFocus();
}

bool openAddress(const wxString& address) {
    wxString a = address;
    a.Trim().Trim(false);
    if (a.IsEmpty()) return false;

#ifdef __WXMSW__
    // "open" сам выбирает: браузер для URL, программу/проводник для файла.
    // Никаких подтверждений — так решил заказчик.
    const HINSTANCE r = ::ShellExecuteW(nullptr, L"open", a.wc_str(),
                                        nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(r) > 32;
#else
    return wxLaunchDefaultBrowser(a);
#endif
}

bool looksLikeAddress(const wxString& text) {
    wxString s = text;
    s.Trim().Trim(false);
    if (s.IsEmpty() || s.Contains(" ") || s.Contains("\n") || s.Contains("\r"))
        return false;

    if (s.Contains("://")) return true;                 // http, https, file, ...
    if (s.StartsWith("\\\\")) return true;              // \\сервер\папка
    if (s.length() > 2 && s[1] == ':' &&
        (s[2] == '\\' || s[2] == '/')) return true;     // C:\..., C:/...

    // Схема без слешей: mailto:, tel:, ms-settings:, steam:
    const int colon = s.Find(':');
    if (colon > 0 && colon < 32) return true;

    if (s.Contains("\\") || s.Contains("/")) return true;
    if (s.Lower().StartsWith("www.")) return true;

    // Голое имя программы или файла: calc.exe, notepad, ГОСТ.pdf
    static const wxChar* const exts[] = {
        wxS(".exe"), wxS(".bat"), wxS(".cmd"), wxS(".com"), wxS(".msc"), wxS(".lnk"),
        wxS(".pdf"), wxS(".doc"), wxS(".docx"), wxS(".xls"), wxS(".xlsx"), wxS(".txt"),
        wxS(".chm"), wxS(".hlp"), wxS(".htm"), wxS(".html"), wxS(".dwg"),
        wxS(".png"), wxS(".jpg")
    };
    const wxString lower = s.Lower();
    for (const wxChar* ext : exts)
        if (lower.EndsWith(ext)) return true;

    return false;
}

} // namespace NotesMarkup
