#pragma once
#include <vector>
#include <wx/string.h>
#include <wx/colour.h>

class wxDC;
class wxWindow;
class PartRepository;
class MaterialRepository;

struct Part;
struct Route;

// ============================================================
//  Печатные формы: рецепт термообработки и технологическая карта.
//
//  Документ строится в пунктах (1/72 дюйма), лист A4 книжный.
//  Разметка одна для всех трёх выводов: предпросмотр (wxMemoryDC),
//  печать (wxPrinterDC) и PDF (wxPdfDC). В печатном листе нет
//  привязки к печи/контроллеру — только технология.
// ============================================================
namespace PrintForms {

struct StepRow {
    int number = 0;
    int temp = 0;
    int rateMin = 0;
    int holdMin = 0;
    int totalMin = 0;
};

struct Operation {
    int      number = 0;      // номер операции в карте (1..3)
    wxString mode;
    wxString recipe;
    wxString cooling;
    wxString notes;           // примечание рецепта (уже без Markdown-ссылок)
    std::vector<StepRow> steps;
    int      totalMin = 0;
};

// Одна операция рисования. Координаты и размеры — в пунктах.
struct Op {
    enum Type { Text, Line, Rect };
    Type     type = Text;
    double   x = 0, y = 0;       // Text/Line/Rect: левый верхний угол; Line: начало
    double   x2 = 0, y2 = 0;     // Line: конец
    double   w = 0, h = 0;       // Rect
    double   radius = 0;         // Rect: скругление (0 — обычный)
    wxString text;
    double   fontPt = 10.0;
    bool     bold = false;
    wxColour colour;             // текст / линия / обводка
    wxColour fill;               // заливка прямоугольника
    bool     hasFill = false;
    bool     hasStroke = false;
    double   lineWidth = 1.0;
};

struct Page {
    std::vector<Op> ops;
};

struct Document {
    bool     isRoute = false;
    wxString name;              // «Название» рецепта или карты
    wxString material;          // «30Х13 (ГОСТ 5632)» или «—»
    wxString thickness;         // «30 мм» / «не указана»
    wxString hardness;          // «46 HRC» / «не задана» (только карта)
    wxString mode;              // режим (только рецепт)
    wxString cooling;           // среда охлаждения (только рецепт)
    wxString notes;             // примечание (только рецепт)
    std::vector<StepRow> steps; // шаги (только рецепт)
    int      totalMin = 0;      // всего по программе (только рецепт)
    std::vector<Operation> operations; // операции (только карта)
    wxString formedAt;          // «17.12.2026 19:40»
    std::vector<Page> pages;
};

// Собрать документ и разложить его по страницам.
// materials нужен для вывода ГОСТ; если nullptr — материал печатается без ГОСТ.
Document buildRecipe(const Part& part, MaterialRepository* materials);
Document buildRoute(const Route& route, PartRepository& parts,
                    MaterialRepository& materials);

// Нарисовать страницу. scale — пикселей на пункт; offset — начало листа
// в координатах DC. Для wxPdfDC (карта режима wxMM_POINTS) scale = 1,
// offset = 0 — функция сама выберет «точечные» шрифты.
void renderPage(wxDC& dc, const Page& page,
                double scale, double offsetX = 0, double offsetY = 0);

// Сохранить документ в PDF (напрямую через wxPdfDocument, без PDF-принтера).
bool savePdf(const Document& doc, const wxString& path, wxString& error);

// Открыть системный диалог печати и распечатать все страницы.
// Возвращает false только при ошибке печати (отмена — не ошибка).
bool print(wxWindow* parent, const Document& doc);

// Заголовок документа: «Рецепт термообработки «…»» / «Технологическая карта «…»».
wxString title(const Document& doc);
// Имя файла по умолчанию для сохранения PDF.
wxString suggestedFileName(const Document& doc);

} // namespace PrintForms
