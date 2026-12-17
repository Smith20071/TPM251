#include "services/PrintForms.h"
#include "data/Models.h"
#include "data/PartRepository.h"
#include "data/MaterialRepository.h"
#include "utils/NotesMarkup.h"

#include <wx/wx.h>
#include <wx/dcmemory.h>
#include <wx/datetime.h>
#include <wx/filefn.h>
#include <wx/print.h>
#include <wx/tokenzr.h>
#include <wx/pdfdc.h>
#include <wx/pdfdocument.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace PrintForms {
namespace {

// ------------------------------------------------------------
//  Геометрия листа и общие константы.
//  Числа подобраны по утверждённому макету (A4, 150 dpi → пункты).
// ------------------------------------------------------------
const double kPageW = 595.28;
const double kPageH = 841.89;
const double kMl = 48.0;
const double kMr = 48.0;
const double kContentW = kPageW - kMl - kMr;
// Ниже этой линии заканчивается основной поток; подпись и подвал — ниже.
const double kFlowBottom = kPageH - 100.0;

const wxColour kInk(27, 33, 43);
const wxColour kMuted(96, 106, 122);
const wxColour kNavY(27, 66, 112);
const wxColour kRule(42, 66, 98);
const wxColour kLine(178, 190, 205);
const wxColour kSoft(224, 230, 238);
const wxColour kHeadBg(237, 243, 250);
const wxColour kNoteInk(58, 68, 82);
const wxColour kNoteBar(196, 208, 223);

const double kCols[5] = { 36.50, 114.25, 172.80, 96.00, 79.73 }; // 499.28

// GDI трактует высоту шрифта как высоту знакоместа, а wxPdfDocument —
// как кегль: для Segoe UI текст в GDI получается примерно в 1,263 раза
// у́же. Подгоняем размер GDI-шрифта, чтобы предпросмотр/печать совпадали
// с PDF (проверено по ширине строк в обоих выводах).
const double kGdiFontFactor = 1.263;

wxString U(const std::string& s) {
    return wxString::FromUTF8(s);
}

wxString notesText(const std::string& s) {
    wxString t = NotesMarkup::plainText(U(s));
    t.Trim(true).Trim(false);
    return t;
}

wxString thicknessText(double mm) {
    if (mm <= 0.0) return wxS("не указана");
    wxString s = wxString::Format(wxS("%.1f"), mm);
    if (s.EndsWith(wxS(".0"))) s.RemoveLast(2);
    return s + wxS(" мм");
}

wxString materialText(const wxString& name, const wxString& gost) {
    if (name.IsEmpty()) return gost.IsEmpty() ? wxS("—") : gost;
    if (gost.IsEmpty()) return name;
    return name + wxS(" (") + gost + wxS(")");
}

// «125 мин (2 ч 05 мин)»; для времени меньше часа — просто «45 мин».
wxString totalMinutesText(int minutes) {
    if (minutes < 60) return wxString::Format(wxS("%d мин"), minutes);
    const int h = minutes / 60;
    const int m = minutes % 60;
    return wxString::Format(wxS("%d мин (%d ч %02d мин)"), minutes, h, m);
}

std::vector<StepRow> makeSteps(const std::vector<Step>& src) {
    std::vector<StepRow> out;
    out.reserve(src.size());
    for (const auto& s : src) {
        StepRow r;
        r.number = s.number;
        r.temp = s.temp;
        r.rateMin = s.rate_min;
        r.holdMin = s.hold_min;
        r.totalMin = s.rate_min + s.hold_min;
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(),
              [](const StepRow& a, const StepRow& b) { return a.number < b.number; });
    return out;
}

int sumMinutes(const std::vector<StepRow>& rows) {
    int total = 0;
    for (const auto& r : rows) total += r.totalMin;
    return total;
}

// ------------------------------------------------------------
//  Примитивы документа.
// ------------------------------------------------------------
Op textOp(double x, double y, const wxString& s, double pt, bool bold,
          const wxColour& colour) {
    Op o;
    o.type = Op::Text;
    o.x = x;
    o.y = y;
    o.text = s;
    o.fontPt = pt;
    o.bold = bold;
    o.colour = colour;
    return o;
}

Op lineOp(double x1, double y1, double x2, double y2,
          const wxColour& colour, double width) {
    Op o;
    o.type = Op::Line;
    o.x = x1;
    o.y = y1;
    o.x2 = x2;
    o.y2 = y2;
    o.colour = colour;
    o.lineWidth = width;
    return o;
}

Op fillOp(double x, double y, double w, double h,
          const wxColour& fill, double radius = 0.0) {
    Op o;
    o.type = Op::Rect;
    o.x = x;
    o.y = y;
    o.w = w;
    o.h = h;
    o.radius = radius;
    o.fill = fill;
    o.hasFill = true;
    return o;
}

Op frameOp(double x, double y, double w, double h,
           const wxColour& colour, double width) {
    Op o;
    o.type = Op::Rect;
    o.x = x;
    o.y = y;
    o.w = w;
    o.h = h;
    o.colour = colour;
    o.hasStroke = true;
    o.lineWidth = width;
    return o;
}

// ------------------------------------------------------------
//  Измерение текста для вёрстки.
//  GDI-шрифты в проекте задаются в пикселях: так размер не зависит
//  от DPI экрана и совпадает с PDF-версией (там шрифт в пунктах).
// ------------------------------------------------------------
class Measurer {
public:
    Measurer() : bmp_(16, 16, 24), dc_(bmp_) {}

    double width(const wxString& s, double pt, bool bold) {
        setFont(pt, bold);
        wxCoord w = 0, h = 0;
        dc_.GetTextExtent(s, &w, &h);
        return static_cast<double>(w) / kScale;
    }

    double height(const wxString& s, double pt, bool bold) {
        setFont(pt, bold);
        wxCoord w = 0, h = 0;
        dc_.GetTextExtent(s, &w, &h);
        return static_cast<double>(h) / kScale;
    }

private:
    void setFont(double pt, bool bold) {
        int px = static_cast<int>(std::lround(pt * kScale * kGdiFontFactor));
        if (px < 1) px = 1;
        wxFontInfo fi(wxSize(0, px));
        fi.FaceName(wxS("Segoe UI"));
        if (bold) fi.Bold();
        dc_.SetFont(wxFont(fi));
    }

    static constexpr double kScale = 4.0; // 4 пикселя на пункт — для точности
    wxBitmap  bmp_;
    wxMemoryDC dc_;
};

// ------------------------------------------------------------
//  Раскладка документа по страницам.
// ------------------------------------------------------------
class Layout {
public:
    explicit Layout(Document& doc) : doc_(doc) {}

    void buildRecipe();
    void buildRoute();

private:
    Document& doc_;
    Measurer  meas_;
    double    y_ = 0.0;

    Page& cur() { return doc_.pages.back(); }

    double widthOf(const wxString& s, double pt, bool bold) {
        return meas_.width(s, pt, bold);
    }

    void textAt(double x, double y, const wxString& s, double pt, bool bold,
                const wxColour& colour) {
        cur().ops.push_back(textOp(x, y, s, pt, bold, colour));
    }

    void centeredAt(double cx, double y, const wxString& s, double pt, bool bold,
                    const wxColour& colour) {
        textAt(cx - widthOf(s, pt, bold) / 2.0, y, s, pt, bold, colour);
    }

    void rightAt(double rightX, double y, const wxString& s, double pt, bool bold,
                 const wxColour& colour) {
        textAt(rightX - widthOf(s, pt, bold), y, s, pt, bold, colour);
    }

    void lineAt(double x1, double y1, double x2, double y2,
                const wxColour& colour, double width) {
        cur().ops.push_back(lineOp(x1, y1, x2, y2, colour, width));
    }

    void fillAt(double x, double y, double w, double h,
                const wxColour& fill, double radius = 0.0) {
        cur().ops.push_back(fillOp(x, y, w, h, fill, radius));
    }

    void frameAt(double x, double y, double w, double h,
                 const wxColour& colour, double width) {
        cur().ops.push_back(frameOp(x, y, w, h, colour, width));
    }

    void newPage();
    void section(const wxString& label);
    void drawTable(const std::vector<StepRow>& rows, bool small);
    double tableHeight(const std::vector<StepRow>& rows, bool small) const;

    std::vector<wxString> wrapLines(const wxString& text, double pt, bool bold,
                                    double maxW);
    void wrappedText(const wxString& text, double pt, bool bold,
                     const wxColour& colour, double x, double maxW,
                     double lineH, bool bar);
    wxString elide(const wxString& s, double pt, bool bold, double maxW);

    void finish();
};

void Layout::newPage() {
    doc_.pages.emplace_back();
    y_ = 70.0;
    wxString h = doc_.isRoute ? wxS("Технологическая карта — «")
                              : wxS("Рецепт термообработки — «");
    h += doc_.name + wxS("»");
    textAt(kMl, 46.08, h, 10.0, true, kNavY);
    lineAt(kMl, 59.0, kPageW - kMr, 59.0, kSoft, 0.48);
}

void Layout::section(const wxString& label) {
    fillAt(kMl, y_ + 0.96, 2.88, 13.44, kNavY);
    textAt(kMl + 9.6, y_ - 0.96, label, 12.0, true, kNavY);
    y_ += 21.12;
}

double Layout::tableHeight(const std::vector<StepRow>& rows, bool small) const {
    const double headH = small ? 24.96 : 29.76;
    const double rowH = small ? 22.08 : 27.84;
    return headH + rowH * static_cast<double>(rows.size());
}

void Layout::drawTable(const std::vector<StepRow>& rows, bool small) {
    const double headH = small ? 24.96 : 29.76;
    const double rowH = small ? 22.08 : 27.84;
    const double hFont = small ? 9.0 : 10.0;
    const double cFont = small ? 11.0 : 12.0;
    const double top = y_;
    const double totalH = headH + rowH * static_cast<double>(rows.size());

    fillAt(kMl, top, kContentW, headH, kHeadBg);

    const wxString h1[5] = {
        wxS("№"), wxS("Температура,"), wxS("Выход на"), wxS("Выдержка,"), wxS("Итого шага,")
    };
    const wxString h2[5] = {
        wxString(), wxS("°C"), wxS("температуру, мин"), wxS("мин"), wxS("мин")
    };

    double x = kMl;
    for (int c = 0; c < 5; ++c) {
        const double cx = x + kCols[c] / 2.0;
        if (!h2[c].IsEmpty()) {
            const double lh = 11.52;
            double ty = top + (headH - 2.0 * lh) / 2.0;
            centeredAt(cx, ty, h1[c], hFont, true, kInk);
            centeredAt(cx, ty + lh, h2[c], hFont, true, kInk);
        } else {
            const double h = meas_.height(h1[c], hFont, true);
            centeredAt(cx, top + (headH - h) / 2.0, h1[c], hFont, true, kInk);
        }
        x += kCols[c];
    }

    double yy = top + headH;
    for (const auto& r : rows) {
        wxString cells[5] = {
            wxString::Format(wxS("%d"), r.number),
            wxString::Format(wxS("%d"), r.temp),
            wxString::Format(wxS("%d"), r.rateMin),
            wxString::Format(wxS("%d"), r.holdMin),
            wxString::Format(wxS("%d"), r.totalMin)
        };
        x = kMl;
        for (int c = 0; c < 5; ++c) {
            const double h = meas_.height(cells[c], cFont, false);
            centeredAt(x + kCols[c] / 2.0, yy + (rowH - h) / 2.0,
                       cells[c], cFont, false, kInk);
            x += kCols[c];
        }
        yy += rowH;
    }

    // Сетка
    frameAt(kMl, top, kContentW, totalH, kLine, 0.96);
    lineAt(kMl, top + headH, kMl + kContentW, top + headH, kLine, 0.48);
    x = kMl;
    for (int c = 0; c < 4; ++c) {
        x += kCols[c];
        lineAt(x, top, x, top + totalH, kLine, 0.48);
    }
    for (size_t i = 1; i < rows.size(); ++i) {
        const double ly = top + headH + rowH * static_cast<double>(i);
        lineAt(kMl, ly, kMl + kContentW, ly, kSoft, 0.48);
    }

    y_ = top + totalH;
}

std::vector<wxString> Layout::wrapLines(const wxString& text, double pt, bool bold,
                                        double maxW) {
    std::vector<wxString> lines;
    wxString norm = text;
    norm.Replace(wxS("\r\n"), wxS("\n"));
    norm.Replace(wxS("\r"), wxS("\n"));

    size_t start = 0;
    while (start <= norm.length()) {
        const size_t pos = norm.find(wxUniChar('\n'), start);
        const wxString para = (pos == wxString::npos)
                                  ? norm.Mid(start)
                                  : norm.Mid(start, pos - start);

        wxStringTokenizer tk(para, wxS(" \t"), wxTOKEN_STRTOK);
        wxString cur;
        bool any = false;

        while (tk.HasMoreTokens()) {
            any = true;
            wxString word = tk.GetNextToken();

            // Слишком длинное слово (адрес, сплошная строка) рвём по буквам.
            while (word.length() > 1 && meas_.width(word, pt, bold) > maxW) {
                size_t k = word.length() - 1;
                while (k > 1 && meas_.width(word.Left(k), pt, bold) > maxW) --k;
                if (!cur.IsEmpty()) { lines.push_back(cur); cur.Clear(); }
                lines.push_back(word.Left(k));
                word = word.Mid(k);
            }

            if (cur.IsEmpty()) {
                cur = word;
            } else {
                const wxString trial = cur + wxS(" ") + word;
                if (meas_.width(trial, pt, bold) <= maxW) {
                    cur = trial;
                } else {
                    lines.push_back(cur);
                    cur = word;
                }
            }
        }

        if (!cur.IsEmpty()) lines.push_back(cur);
        else if (!any) lines.push_back(wxString()); // пустая строка-абзац

        if (pos == wxString::npos) break;
        start = pos + 1;
    }

    return lines;
}

void Layout::wrappedText(const wxString& text, double pt, bool bold,
                         const wxColour& colour, double x, double maxW,
                         double lineH, bool bar) {
    const std::vector<wxString> lines = wrapLines(text, pt, bold, maxW);
    for (const wxString& ln : lines) {
        if (y_ + lineH > kFlowBottom) newPage();
        if (bar && !ln.IsEmpty()) {
            fillAt(kMl, y_ + 0.6, 1.44, 12.0, kNoteBar);
        }
        if (!ln.IsEmpty()) textAt(x, y_, ln, pt, bold, colour);
        y_ += lineH;
    }
}

wxString Layout::elide(const wxString& s, double pt, bool bold, double maxW) {
    if (maxW <= 0.0) return wxString();
    if (meas_.width(s, pt, bold) <= maxW) return s;
    const wxString dots = wxS("…");
    wxString t = s;
    while (!t.IsEmpty() && meas_.width(t + dots, pt, bold) > maxW) t.RemoveLast();
    return t + dots;
}

void Layout::buildRecipe() {
    doc_.pages.clear();
    doc_.pages.emplace_back();

    centeredAt(kPageW / 2.0, 46.08, wxS("РЕЦЕПТ ТЕРМООБРАБОТКИ"),
               18.0, true, kNavY);
    centeredAt(kPageW / 2.0, 72.96, doc_.name, 22.0, true, kInk);
    lineAt(kMl, 111.36, kPageW - kMr, 111.36, kRule, 1.44);

    y_ = 120.96;
    const wxString labels[4] = {
        wxS("Материал"), wxS("Режим"), wxS("Толщина детали"), wxS("Среда охлаждения")
    };
    const wxString values[4] = { doc_.material, doc_.mode, doc_.thickness, doc_.cooling };
    for (int i = 0; i < 4; ++i) {
        textAt(kMl + 0.96, y_ + 3.84, labels[i], 11.0, false, kMuted);
        textAt(kMl + 144.0, y_ + 1.92, values[i], 12.0, true, kInk);
        y_ += 23.04;
        lineAt(kMl, y_ - 0.48, kPageW - kMr, y_ - 0.48, kSoft, 0.48);
    }
    y_ += 16.32;

    const double needTable = doc_.steps.empty()
                                 ? 21.12 + 15.84
                                 : 21.12 + 29.76 + doc_.steps.size() * 27.84 + 8.64 + 14.0;
    if (y_ + needTable > kFlowBottom) newPage();
    section(wxS("ПРОГРАММА НАГРЕВА"));

    if (doc_.steps.empty()) {
        textAt(kMl, y_, wxS("Шаги не заданы."), 11.0, false, kNoteInk);
        y_ += 15.84 + 28.8;
    } else {
        drawTable(doc_.steps, false);
        y_ += 8.64;
        rightAt(kPageW - kMr, y_,
                wxS("Всего по программе: ") + totalMinutesText(doc_.totalMin),
                12.0, true, kNavY);
        y_ += 28.8;
    }

    if (!doc_.notes.IsEmpty()) {
        if (y_ + 21.12 + 15.84 > kFlowBottom) newPage();
        section(wxS("ПРИМЕЧАНИЕ"));
        wrappedText(doc_.notes, 11.0, false, kNoteInk, kMl, kContentW, 15.84, false);
    }

    finish();
}

void Layout::buildRoute() {
    doc_.pages.clear();
    doc_.pages.emplace_back();

    centeredAt(kPageW / 2.0, 46.08, wxS("ТЕХНОЛОГИЧЕСКАЯ КАРТА"),
               18.0, true, kNavY);
    centeredAt(kPageW / 2.0, 72.96, doc_.name, 22.0, true, kInk);
    lineAt(kMl, 111.36, kPageW - kMr, 111.36, kRule, 1.44);

    textAt(kMl, 120.96, wxS("Материал"), 9.0, false, kMuted);
    textAt(kMl, 133.92, doc_.material, 12.0, true, kInk);
    textAt(kMl + 216.0, 120.96, wxS("Толщина"), 9.0, false, kMuted);
    textAt(kMl + 216.0, 133.92, doc_.thickness, 12.0, true, kInk);
    textAt(kMl + 345.6, 120.96, wxS("Целевая твёрдость"), 9.0, false, kMuted);
    textAt(kMl + 345.6, 133.92, doc_.hardness, 12.0, true, kInk);
    lineAt(kMl, 156.48, kPageW - kMr, 156.48, kSoft, 0.48);
    y_ = 168.0;

    if (doc_.operations.empty()) {
        textAt(kMl, y_, wxS("Операции не заданы."), 11.0, false, kNoteInk);
        y_ += 15.84;
    }

    for (const auto& op : doc_.operations) {
        const double tH = tableHeight(op.steps, true);
        const double need = 23.04 + 5.76 + 17.28 +
                            (op.steps.empty() ? 15.84 + 14.4
                                              : tH + 5.76 + 17.28);
        if (y_ + need > kFlowBottom) newPage();

        // Плашка-заголовок операции
        fillAt(kMl, y_, kContentW, 23.04, kHeadBg, 2.4);
        wxString htxt = wxString::Format(wxS("Операция %d.  %s"),
                                         op.number, op.mode.c_str());
        textAt(kMl + 8.64, y_ + 3.36, htxt, 12.0, true, kNavY);

        // «Рецепт: …» справа в плашке; если не помещается — сокращаем.
        const wxString rtxt = wxS("Рецепт: ") + op.recipe;
        const double rightEdge = kMl + kContentW - 8.64;
        const double avail = rightEdge - (kMl + 8.64 + widthOf(htxt, 12.0, true)) - 12.0;
        if (avail > 30.0) {
            rightAt(rightEdge, y_ + 5.76, elide(rtxt, 10.0, false, avail),
                    10.0, false, kMuted);
        }
        y_ += 23.04 + 5.76;

        // Среда охлаждения
        textAt(kMl + 0.96, y_, wxS("Среда охлаждения:"), 10.0, false, kMuted);
        textAt(kMl + 120.96, y_, op.cooling, 11.0, true, kInk);
        y_ += 17.28;

        if (op.steps.empty()) {
            textAt(kMl, y_, wxS("Шаги не заданы."), 11.0, false, kNoteInk);
            y_ += 15.84 + 14.4;
        } else {
            drawTable(op.steps, true);
            y_ += 5.76;
            rightAt(kMl + kContentW, y_,
                    wxS("Итого по операции: ") + totalMinutesText(op.totalMin),
                    10.0, true, kNavY);
            y_ += 17.28;
        }

        if (!op.notes.IsEmpty()) {
            wrappedText(wxS("Примечание: ") + op.notes, 9.0, false, kNoteInk,
                        kMl + 6.72, kContentW - 6.72, 12.96, true);
        }
        y_ += 14.4;
    }

    if (!doc_.notes.IsEmpty()) {
        if (y_ + 21.12 + 14.4 > kFlowBottom) newPage();
        section(wxS("ПРИМЕЧАНИЕ К КАРТЕ"));
        wrappedText(doc_.notes, 10.0, false, kNoteInk, kMl, kContentW, 14.4, false);
    }

    finish();
}

void Layout::finish() {
    Page& last = doc_.pages.back();
    const double sy = kPageH - 82.56;
    const double lx = kMl + 74.88;

    last.ops.push_back(textOp(kMl, sy, wxS("Исполнитель"), 10.0, false, kMuted));
    last.ops.push_back(lineOp(lx, sy + 12.96, lx + 120.0, sy + 12.96, kMuted, 0.48));
    last.ops.push_back(textOp(lx + 139.2, sy, wxS("Подпись"), 10.0, false, kMuted));
    last.ops.push_back(lineOp(lx + 192.0, sy + 12.96, lx + 292.8, sy + 12.96, kMuted, 0.48));
    last.ops.push_back(textOp(lx + 312.0, sy, wxS("Дата"), 10.0, false, kMuted));
    last.ops.push_back(lineOp(lx + 345.6, sy + 12.96, kPageW - kMr, sy + 12.96, kMuted, 0.48));

    const int total = static_cast<int>(doc_.pages.size());
    const double footLineY = kPageH - 37.44;
    const double footTextY = kPageH - 30.72;

    for (int i = 0; i < total; ++i) {
        Page& p = doc_.pages[static_cast<size_t>(i)];
        p.ops.push_back(lineOp(kMl, footLineY, kPageW - kMr, footLineY, kSoft, 0.48));
        p.ops.push_back(textOp(kMl, footTextY,
                               wxS("HeatControl · сформировано ") + doc_.formedAt,
                               8.0, false, kMuted));
        const wxString num = wxString::Format(wxS("Стр. %d из %d"), i + 1, total);
        p.ops.push_back(textOp(kPageW - kMr - meas_.width(num, 8.0, false),
                               footTextY, num, 8.0, false, kMuted));
    }
}

// ------------------------------------------------------------
//  Печать через штатный диалог Windows.
// ------------------------------------------------------------
class FormPrintout : public wxPrintout {
public:
    explicit FormPrintout(const Document& doc)
        : wxPrintout(title(doc)), doc_(doc) {}

    bool OnPrintPage(int page) override {
        wxDC* dc = GetDC();
        if (!dc) return false;
        if (page < 1 || page > static_cast<int>(doc_.pages.size())) return false;

        int w = 0, h = 0;
        dc->GetSize(&w, &h);
        if (w <= 0 || h <= 0) return false;

        // Лист A4 вписываем в область печати принтера, сохраняя поля.
        const double s = std::min(static_cast<double>(w) / kPageW,
                                  static_cast<double>(h) / kPageH);
        const double ox = (static_cast<double>(w) - kPageW * s) / 2.0;
        const double oy = (static_cast<double>(h) - kPageH * s) / 2.0;
        renderPage(*dc, doc_.pages[static_cast<size_t>(page - 1)], s, ox, oy);
        return true;
    }

    bool HasPage(int page) override {
        return page >= 1 && page <= static_cast<int>(doc_.pages.size());
    }

    void GetPageInfo(int* minPage, int* maxPage,
                     int* selPageFrom, int* selPageTo) override {
        const int n = std::max(1, static_cast<int>(doc_.pages.size()));
        *minPage = 1;
        *maxPage = n;
        *selPageFrom = 1;
        *selPageTo = n;
    }

private:
    const Document& doc_;
};

} // namespace

// ============================================================
//  Сборка документов
// ============================================================
Document buildRecipe(const Part& part, MaterialRepository* materials) {
    Document d;
    d.isRoute = false;
    d.name = U(part.name);

    wxString matName = U(part.material_name);
    wxString matGost;
    if (materials) {
        Material m;
        if (materials->getById(part.material_id, m)) {
            matGost = U(m.gost);
            if (matName.IsEmpty()) matName = U(m.name);
        }
    }
    d.material = materialText(matName, matGost);
    d.mode = part.mode_name.empty() ? wxS("—") : U(part.mode_name);
    d.cooling = part.cooling_name.empty() ? wxS("—") : U(part.cooling_name);
    d.thickness = thicknessText(part.thickness);
    d.notes = notesText(part.notes);
    d.steps = makeSteps(part.steps);
    d.totalMin = sumMinutes(d.steps);
    d.formedAt = wxDateTime::Now().Format(wxS("%d.%m.%Y %H:%M"));

    Layout layout(d);
    layout.buildRecipe();
    return d;
}

Document buildRoute(const Route& route, PartRepository& parts,
                    MaterialRepository& materials) {
    Document d;
    d.isRoute = true;
    d.name = U(route.name);

    wxString matName = U(route.material_name);
    wxString matGost;
    {
        Material m;
        if (materials.getById(route.material_id, m)) {
            matGost = U(m.gost);
            if (matName.IsEmpty()) matName = U(m.name);
        }
    }
    d.material = materialText(matName, matGost);
    d.thickness = thicknessText(route.thickness);
    d.hardness = route.hard_target > 0
                     ? wxString::Format(wxS("%d HRC"), route.hard_target)
                     : wxS("не задана");
    d.notes = notesText(route.notes);
    d.formedAt = wxDateTime::Now().Format(wxS("%d.%m.%Y %H:%M"));

    const int modeIds[3] = { route.mode1_id, route.mode2_id, route.mode3_id };
    const int partIds[3] = { route.part1_id, route.part2_id, route.part3_id };
    const std::string* modeNames[3] = {
        &route.mode1_name, &route.mode2_name, &route.mode3_name
    };
    const std::string* partNames[3] = {
        &route.part1_name, &route.part2_name, &route.part3_name
    };

    for (int i = 0; i < 3; ++i) {
        if (modeIds[i] <= 0 && partIds[i] <= 0) continue;

        Operation op;
        op.number = i + 1;
        op.mode = modeNames[i]->empty() ? wxS("—") : U(*modeNames[i]);
        op.cooling = wxS("—");

        Part p;
        const bool hasPart = partIds[i] > 0 && parts.getById(partIds[i], p);
        if (hasPart) {
            op.recipe = U(p.name);
            op.cooling = p.cooling_name.empty() ? wxS("—") : U(p.cooling_name);
            op.notes = notesText(p.notes);
            op.steps = makeSteps(p.steps);
            op.totalMin = sumMinutes(op.steps);
        } else if (partIds[i] > 0) {
            op.recipe = partNames[i]->empty() ? wxS("не найден") : U(*partNames[i]) + wxS(" (не найден)");
        } else {
            op.recipe = wxS("не выбран");
        }

        d.operations.push_back(op);
    }

    Layout layout(d);
    layout.buildRoute();
    return d;
}

// ============================================================
//  Вывод: wxDC (экран/принтер) и wxPdfDC (PDF)
// ============================================================
void renderPage(wxDC& dc, const Page& page,
                double scale, double offsetX, double offsetY) {
    const bool pdf = dynamic_cast<wxPdfDC*>(&dc) != nullptr;

    for (const Op& op : page.ops) {
        switch (op.type) {
        case Op::Text: {
            wxFontInfo fi = pdf ? wxFontInfo(op.fontPt)
                                : wxFontInfo(wxSize(0, std::max(1, static_cast<int>(
                                      std::lround(op.fontPt * scale * kGdiFontFactor)))));
            fi.FaceName(wxS("Segoe UI"));
            if (op.bold) fi.Bold();
            dc.SetFont(wxFont(fi));
            dc.SetTextForeground(op.colour);
            const long x = std::lround(offsetX + op.x * scale);
            const long y = std::lround(offsetY + op.y * scale);
            dc.DrawText(op.text, x, y);
            break;
        }
        case Op::Line: {
            const double lw = op.lineWidth * (pdf ? 1.0 : scale);
            const int pw = std::max(1, static_cast<int>(std::ceil(lw)));
            dc.SetPen(wxPen(op.colour, pw));
            dc.DrawLine(std::lround(offsetX + op.x * scale),
                        std::lround(offsetY + op.y * scale),
                        std::lround(offsetX + op.x2 * scale),
                        std::lround(offsetY + op.y2 * scale));
            break;
        }
        case Op::Rect: {
            if (op.hasStroke) {
                const double lw = op.lineWidth * (pdf ? 1.0 : scale);
                dc.SetPen(wxPen(op.colour, std::max(1, static_cast<int>(std::ceil(lw)))));
            } else {
                dc.SetPen(*wxTRANSPARENT_PEN);
            }
            dc.SetBrush(op.hasFill ? wxBrush(op.fill) : *wxTRANSPARENT_BRUSH);

            const long x = std::lround(offsetX + op.x * scale);
            const long y = std::lround(offsetY + op.y * scale);
            const long w = std::lround(op.w * scale);
            const long h = std::lround(op.h * scale);
            if (op.radius > 0.0) {
                dc.DrawRoundedRectangle(x, y, w, h,
                                        std::lround(op.radius * scale));
            } else {
                dc.DrawRectangle(x, y, w, h);
            }
            break;
        }
        }
    }
}

bool savePdf(const Document& doc, const wxString& path, wxString& error) {
    wxPrintData data;
    data.SetOrientation(wxPORTRAIT);
    data.SetPaperId(wxPAPER_A4);
    data.SetFilename(path);

    {
        wxPdfDC dc(data);
        dc.SetMapModeStyle(wxPDF_MAPMODESTYLE_PDF);
        dc.SetMapMode(wxMM_POINTS);

        if (!dc.StartDoc(title(doc))) {
            error = wxS("Не удалось начать формирование PDF-документа.");
            return false;
        }
        // StartDoc создаёт документ и сам ставит служебные Title/Author
        // «wxPdfDC» — перезаписываем их после начала документа.
        if (wxPdfDocument* pdf = dc.GetPdfDocument()) {
            pdf->SetTitle(title(doc));
            pdf->SetAuthor(wxS("HeatControl"));
            pdf->SetCreator(wxS("HeatControl"));
            pdf->SetSubject(doc.isRoute ? wxS("Технологическая карта термообработки")
                                        : wxS("Рецепт термообработки"));
        }
        for (const Page& page : doc.pages) {
            dc.StartPage();
            renderPage(dc, page, 1.0, 0.0, 0.0);
            dc.EndPage();
        }
        dc.EndDoc();
    }

    if (!wxFileExists(path)) {
        error = wxS("Файл PDF не создан (нет прав на запись?).");
        return false;
    }
    return true;
}

bool print(wxWindow* parent, const Document& doc) {
    if (doc.pages.empty()) return false;

    wxPrintDialogData data;
    data.GetPrintData().SetPaperId(wxPAPER_A4);
    data.GetPrintData().SetOrientation(wxPORTRAIT);

    wxPrinter printer(&data);
    FormPrintout printout(doc);

    if (!printer.Print(parent, &printout, true)) {
        if (wxPrinter::GetLastError() == wxPRINTER_ERROR) {
            wxMessageBox(wxS("Не удалось напечатать документ.\nПроверьте принтер."),
                         wxS("Печать"), wxOK | wxICON_ERROR, parent);
            return false;
        }
        // Отмена пользователем — не ошибка.
    }
    return true;
}

wxString title(const Document& doc) {
    if (doc.isRoute) return wxS("Технологическая карта «") + doc.name + wxS("»");
    return wxS("Рецепт термообработки «") + doc.name + wxS("»");
}

wxString suggestedFileName(const Document& doc) {
    wxString safe = doc.name;
    const wxString bad = wxS("<>:\"/\\|?*");
    for (size_t i = 0; i < safe.length(); ++i) {
        if (static_cast<unsigned int>(safe[i].GetValue()) < 32 ||
            bad.Find(safe[i]) != wxNOT_FOUND) {
            safe[i] = wxUniChar('_');
        }
    }
    safe.Trim(true).Trim(false);
    while (safe.EndsWith(wxS(".")) || safe.EndsWith(wxS(" "))) safe.RemoveLast();
    if (safe.IsEmpty()) safe = wxS("документ");

    return (doc.isRoute ? wxS("Техкарта — ") : wxS("Рецепт — "))
           + safe + wxS(".pdf");
}

} // namespace PrintForms
