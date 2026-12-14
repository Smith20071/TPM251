#pragma once
#include <wx/string.h>
#include <vector>

class wxTextCtrl;

// ============================================================
//  Ссылки в примечаниях.
//
//  Примечание остаётся обычным текстом в базе (notes TEXT, UTF-8),
//  а ссылка записывается Markdown-разметкой:
//
//     [Название](https://example.com/page)
//     [Калькулятор](<C:\Windows\System32\calc.exe>)
//
//  Если в адресе есть пробелы, скобки или другие «мешающие» символы,
//  он заключается в угловые скобки — так разметку не сломать.
//  Кнопка «Вставить ссылку…» делает это сама, вручную печатать не нужно.
//
//  Ограничений на адрес нет: веб-ссылка, файл, папка, программа.
//  Открывается сразу, без переспросов (решение заказчика).
// ============================================================
struct NoteLink {
    wxString title;     // подпись, которую видит оператор
    wxString address;   // адрес: URL, путь к файлу или программа
};

namespace NotesMarkup {

// Все ссылки в тексте, по порядку.
std::vector<NoteLink> links(const wxString& text);

// Текст для списка: разметка заменяется подписью ссылки.
// Нужно потому, что колонка «Примечание» обрезается на 50-60 символах
// и сырая разметка выглядела бы мусором.
wxString plainText(const wxString& text);

// HTML для окна просмотра: текст экранируется, ссылки становятся
// <a href="hc:N">Подпись</a>. Адреса складываются в addresses
// (N — индекс в этом векторе): так в href не попадают пробелы,
// обратные слеши и прочие символы, которые ломают HTML.
wxString toHtml(const wxString& text, std::vector<wxString>& addresses);

// Разметка для вставки в текст. Пустое название заменяется адресом.
wxString makeMarkup(const wxString& title, const wxString& address);

// Вставить разметку в позицию курсора (выделение заменяется) и выделить её.
void insertAtCaret(wxTextCtrl* ctrl, const wxString& title, const wxString& address);

// Открыть адрес: http/https и прочие схемы — браузером по умолчанию,
// файл/папка/программа — как в проводнике (ShellExecute "open").
bool openAddress(const wxString& address);

// Похоже ли на адрес — чтобы предложить его в окне вставки,
// если оператор уже скопировал ссылку.
bool looksLikeAddress(const wxString& text);

} // namespace NotesMarkup
