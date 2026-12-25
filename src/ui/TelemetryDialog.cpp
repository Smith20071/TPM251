#include "ui/TelemetryDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include "ui/SelectRunDialog.h"
#include "data/SettingsRepository.h"
#include "services/PidTestRegistry.h"
#include "app/App.h"
#include <wx/dcbuffer.h>
#include <wx/datetime.h>
#include <algorithm>
#include <cmath>

// ============================================================
//  Вспомогательные функции
// ============================================================
namespace {

wxDateTime parseIso(const std::string& s) {
    wxDateTime t;
    t.ParseFormat(wxString::FromUTF8(s), "%Y-%m-%d %H:%M:%S");
    return t;
}

std::string toIso(const wxDateTime& t) {
    return t.Format("%Y-%m-%d %H:%M:%S").ToStdString();
}

wxDECLARE_EVENT(EVT_OVERVIEW_SEEK, wxCommandEvent);
wxDEFINE_EVENT(EVT_OVERVIEW_SEEK, wxCommandEvent);

// Масштабы в минутах: 1, 5, 10, 30, 1ч, 3ч, 6ч, 10ч, 24ч
const int kScaleMinutes[] = { 1, 5, 10, 30, 60, 180, 360, 600, 1440 };
const int kScaleCount = 9;

// Ось температуры на графиках телеметрии фиксированная: 0..1300 °C
const double kGraphTempMin = 0.0;
const double kGraphTempMax = 1300.0;

// Ручной масштаб оси температуры: верхняя граница, °C.
const int kTempScaleMax[] = { 100, 200, 300, 500, 750, 1000, 1300 };
const int kTempScaleCount = 7;

// Шаг подписи оси температуры подбирается под верхнюю границу и высоту
// графика, чтобы подписи не налезали друг на друга.
int chooseTempStep(int maxTemp, int plotHeight) {
    static const int steps[] = { 1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000 };
    const int maxIntervals = std::max(2, plotHeight / 36);
    for (int s : steps) {
        const int intervals = (maxTemp + s - 1) / s;
        if (intervals <= maxIntervals) return s;
    }
    return maxTemp > 0 ? maxTemp : 100;
}

// Уставку шага показываем только пока прибор в «Работе». Для новых строк
// есть колонка mode; у старых строк её нет — тогда признаком служит
// мгновенная уставка, которая и раньше читалась только в режиме 1.
bool showTargetSetpoint(const TelemetryPoint& p) {
    if (!p.has_target_setpoint) return false;
    if (p.has_mode) return p.mode == 1;
    return p.has_setpoint;
}

const wxColour kPowerColour(150, 80, 180);

} // namespace

// ============================================================
//  ChartPanel
// ============================================================
class ChartPanel : public wxPanel {
public:
    explicit ChartPanel(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                  wxFULL_REPAINT_ON_RESIZE)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(wxSize(300, 200));
        Bind(wxEVT_PAINT,         &ChartPanel::onPaint,      this);
        Bind(wxEVT_MOUSEWHEEL,    &ChartPanel::onWheel,      this);
        Bind(wxEVT_MOTION,        &ChartPanel::onMouseMove,  this);
        Bind(wxEVT_LEAVE_WINDOW,  &ChartPanel::onMouseLeave, this);
    }

    void setData(const std::vector<TelemetryPoint>* view,
                 const wxDateTime& from, const wxDateTime& to)
    {
        view_ = view;
        from_ = from;
        to_   = to;
        mousePos_ = wxPoint(-1, -1);
        Refresh();
    }

    void setTempMax(int maxTemp) {
        if (maxTemp <= 0) maxTemp = 1300;
        if (tempMax_ == maxTemp) return;
        tempMax_ = maxTemp;
        Refresh();
    }
    void setDrawXLabels(bool v) {
        if (drawXLabels_ == v) return;
        drawXLabels_ = v;
        Refresh();
    }

private:
    void onWheel(wxMouseEvent& e) {
        wxMouseEvent copy(e);
        wxPostEvent(GetParent(), copy);
    }

    void onMouseMove(wxMouseEvent& e) {
        mousePos_ = e.GetPosition();
        Refresh();
    }

    void onMouseLeave(wxMouseEvent&) {
        mousePos_ = wxPoint(-1, -1);
        Refresh();
    }

    void onPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxSize sz = GetClientSize();
        int W = sz.x, H = sz.y;
        if (W <= 0 || H <= 0) return;

        dc.SetBackground(wxBrush(*wxWHITE));
        dc.Clear();

        // Сверху оставлено место для легенды и текущих значений; справа —
        // небольшой отступ под подписи нижней панели мощности.
        const int padL = 55, padR = 60, padT = 116, padB = 25;
        wxRect plot(padL, padT, W - padL - padR, H - padT - padB);
        if (plot.width <= 10 || plot.height <= 10) return;

        dc.SetPen(wxPen(wxColour(120, 120, 120), 1));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(plot);

        dc.SetPen(wxPen(wxColour(225, 225, 225), 1));
        const int tempStep = chooseTempStep(tempMax_, plot.height);
        for (int v = tempStep; v < tempMax_; v += tempStep) {
            const int y = plot.y + plot.height -
                          static_cast<int>(static_cast<double>(v) / tempMax_ * plot.height);
            dc.DrawLine(plot.x, y, plot.x + plot.width, y);
        }
        for (int i = 1; i < 6; ++i) {
            int x = plot.x + plot.width * i / 6;
            dc.DrawLine(x, plot.y, x, plot.y + plot.height);
        }

        if (!view_ || view_->empty()) {
            dc.SetTextForeground(wxColour(150, 150, 150));
            dc.SetFont(wxFont(10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_ITALIC,
                              wxFONTWEIGHT_NORMAL));
            dc.DrawText("Нет данных за выбранный интервал",
                        plot.x + 10, plot.y + plot.height / 2 - 8);
            return;
        }

        const auto& pts = *view_;

        // Ось температуры: 0..tempMax_. Масштаб выбирает пользователь;
        // при прокрутке и смене временного масштаба он не меняется.
        const double mn = kGraphTempMin;
        const double mx = static_cast<double>(tempMax_);

        time_t tFrom = from_.GetTicks();
        time_t tTo   = to_.GetTicks();
        double span  = static_cast<double>(tTo - tFrom);
        if (span <= 0) span = 1.0;

        auto xFor = [&](const wxString& iso) -> int {
            wxDateTime t = parseIso(iso.ToStdString());
            if (!t.IsValid()) return plot.x;
            double frac = (static_cast<double>(t.GetTicks() - tFrom)) / span;
            if (frac < 0) frac = 0;
            if (frac > 1) frac = 1;
            return plot.x + static_cast<int>(frac * plot.width);
        };
        auto yFor = [&](double v) -> int {
            double norm = (v - mn) / (mx - mn);
            if (norm < 0) norm = 0;
            if (norm > 1) norm = 1;
            return plot.y + plot.height - static_cast<int>(norm * plot.height);
        };
        // Мощность вынесена в отдельную нижнюю панель PowerChartPanel:
        // импульсный выход 0/100 % больше не перекрывает температуру.

        // Целевая уставка текущего шага (синяя сплошная) — основная уставка.
        dc.SetPen(wxPen(wxColour(45, 110, 210), 2));
        wxPoint prevTgt; bool haveTgt = false;
        for (const auto& p : pts) {
            if (!showTargetSetpoint(p)) continue;
            wxPoint pt(xFor(wxString::FromUTF8(p.created_at)), yFor(p.target_setpoint));
            if (haveTgt) dc.DrawLine(prevTgt, pt);
            prevTgt = pt; haveTgt = true;
        }

        // Мгновенная уставка прибора (голубой пунктир; бывает только в «Работа»).
        dc.SetPen(wxPen(wxColour(0, 150, 70), 1, wxPENSTYLE_SHORT_DASH));
        wxPoint prevS; bool haveS = false;
        for (const auto& p : pts) {
            if (!p.has_setpoint) continue;
            wxPoint pt(xFor(wxString::FromUTF8(p.created_at)), yFor(p.setpoint));
            if (haveS) dc.DrawLine(prevS, pt);
            prevS = pt; haveS = true;
        }

        // Температура (красная)
        dc.SetPen(wxPen(wxColour(200, 60, 60), 2));
        wxPoint prevT; bool haveT = false;
        for (const auto& p : pts) {
            wxPoint pt(xFor(wxString::FromUTF8(p.created_at)), yFor(p.temp));
            if (haveT) dc.DrawLine(prevT, pt);
            prevT = pt; haveT = true;
        }

        // Ось Y
        dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(wxColour(60, 60, 60));
        for (int v = 0; v <= tempMax_; v += tempStep) {
            const int y = yFor(static_cast<double>(v));
            wxString s = wxString::Format("%d", v);
            wxSize ts = dc.GetTextExtent(s);
            dc.DrawText(s, plot.x - ts.x - 5, y - ts.y / 2);
        }

        // Ось X (если нижняя панель мощности скрыта — подписи здесь)
        if (drawXLabels_)
        for (int i = 0; i <= 4; ++i) {
            time_t t = tFrom + static_cast<time_t>(span * i / 4.0);
            wxDateTime dt(t);
            wxString s = dt.Format("%H:%M");
            wxSize ts = dc.GetTextExtent(s);
            int x = plot.x + plot.width * i / 4;
            dc.DrawText(s, x - ts.x / 2, plot.y + plot.height + 4);
        }

        // Легенда — в верхней полосе над графиком (раскладка по ширине текста)
        {
            int legendY = 24;
            dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                              wxFONTWEIGHT_NORMAL));
            int lx = plot.x;
            auto legendItem = [&](const wxColour& colour, int width, wxPenStyle style,
                                  const wxString& label) {
                const int itemW = 27 + dc.GetTextExtent(label).x + 16;
                if (lx > plot.x && lx + itemW > plot.x + plot.width) {
                    lx = plot.x;
                    legendY += 16;
                }
                dc.SetPen(wxPen(colour, width, style));
                dc.DrawLine(lx, legendY, lx + 22, legendY);
                dc.SetTextForeground(wxColour(60, 60, 60));
                dc.DrawText(label, lx + 27, legendY - 7);
                lx += 27 + dc.GetTextExtent(label).x + 16;
            };
            legendItem(wxColour(200, 60, 60), 2, wxPENSTYLE_SOLID,
                       wxT("Температура"));
            legendItem(wxColour(45, 110, 210), 2, wxPENSTYLE_SOLID,
                       wxT("Целевая уставка"));
            legendItem(wxColour(0, 150, 70), 1, wxPENSTYLE_SHORT_DASH,
                       wxT("Мгновенная уставка"));
        }

        // Текущие значения — справа вверху, над графиком.
        {
            const auto& last = pts.back();
            const int right = plot.x + plot.width;
            int y = 0;

            dc.SetFont(wxFont(15, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                              wxFONTWEIGHT_BOLD));
            dc.SetTextForeground(wxColour(200, 60, 60));
            wxString cur = wxString::Format("Темп: %.1f °C", last.temp);
            wxSize ts = dc.GetTextExtent(cur);
            dc.DrawText(cur, right - ts.x, y);
            y += ts.y + 1;

            dc.SetFont(wxFont(10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                              wxFONTWEIGHT_BOLD));
            dc.SetTextForeground(wxColour(45, 110, 210));
            wxString target = showTargetSetpoint(last)
                ? wxString::Format("Уст.: %.1f °C", last.target_setpoint)
                : wxString("Уст.: —");
            ts = dc.GetTextExtent(target);
            dc.DrawText(target, right - ts.x, y);
            y += ts.y + 1;

            dc.SetTextForeground(wxColour(0, 135, 65));
            wxString inst = last.has_setpoint
                ? wxString::Format("Мгнв.: %.1f °C", last.setpoint)
                : wxString("Мгнв.: —");
            ts = dc.GetTextExtent(inst);
            dc.DrawText(inst, right - ts.x, y);
            y += ts.y + 1;

            dc.SetTextForeground(kPowerColour);
            wxString power = last.has_output
                ? wxString::Format("Мощн.: %.1f %%", last.output / 10.0)
                : wxString("Мощн.: —");
            ts = dc.GetTextExtent(power);
            dc.DrawText(power, right - ts.x, y);
        }

        // === Tooltip: значение под курсором ===
        if (mousePos_.x >= plot.x && mousePos_.x <= plot.x + plot.width &&
            mousePos_.y >= plot.y && mousePos_.y <= plot.y + plot.height)
        {
            // Найти ближайшую точку по X
            int bestIdx = -1;
            int bestDx = INT_MAX;
            for (size_t i = 0; i < pts.size(); ++i) {
                int px = xFor(wxString::FromUTF8(pts[i].created_at));
                int dx = std::abs(px - mousePos_.x);
                if (dx < bestDx) {
                    bestDx = dx;
                    bestIdx = static_cast<int>(i);
                }
            }

            if (bestIdx >= 0) {
                const auto& p = pts[bestIdx];
                int px = xFor(wxString::FromUTF8(p.created_at));
                int py = yFor(p.temp);

                // Вертикальная линия-указатель
                dc.SetPen(wxPen(wxColour(120, 120, 200), 1, wxPENSTYLE_DOT));
                dc.DrawLine(px, plot.y, px, plot.y + plot.height);

                // Точка на графике
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(wxBrush(wxColour(200, 60, 60)));
                dc.DrawCircle(px, py, 4);
                // Подпись рядом с курсором
                wxDateTime t = parseIso(p.created_at);
                wxString label = wxString::Format("%s  %.1f °C",
                                                  t.Format("%d.%m %H:%M:%S"),
                                                  p.temp);
                if (showTargetSetpoint(p))
                    label += wxString::Format("  |  цель %.1f °C",
                                              p.target_setpoint);
                if (p.has_setpoint)
                    label += wxString::Format("  |  мгн. %.1f °C",
                                              p.setpoint);
                if (p.has_output)
                    label += wxString::Format("  |  мощн. %.1f %%",
                                              p.output / 10.0);
                dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                                  wxFONTWEIGHT_BOLD));
                wxSize ts = dc.GetTextExtent(label);

                int boxX = mousePos_.x + 12;
                int boxY = mousePos_.y - ts.y - 12;
                if (boxX + ts.x + 12 > plot.x + plot.width)
                    boxX = mousePos_.x - ts.x - 20;
                if (boxY < plot.y + 4)
                    boxY = mousePos_.y + 12;

                dc.SetPen(wxPen(wxColour(80, 80, 80), 1));
                dc.SetBrush(wxBrush(wxColour(255, 255, 220)));
                dc.DrawRectangle(boxX - 4, boxY - 4, ts.x + 8, ts.y + 8);

                dc.SetTextForeground(wxColour(30, 30, 30));
                dc.DrawText(label, boxX, boxY);
            }
        }
    }

    const std::vector<TelemetryPoint>* view_ = nullptr;
    wxDateTime from_, to_;
    wxPoint    mousePos_ = wxPoint(-1, -1);
    int        tempMax_ = 1300;
    bool       drawXLabels_ = true;
};

// ============================================================
//  PowerChartPanel — отдельная нижняя панель мощности.
//  По X — то же время, что у ChartPanel; по Y — 0…100 %.
//  Чтобы импульсы 0/100 % не превращались в сплошную штриховку, в каждом
//  пиксельном столбце показывается СРЕДНЯЯ мощность попавших в него точек.
// ============================================================
class PowerChartPanel : public wxPanel {
public:
    explicit PowerChartPanel(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                  wxFULL_REPAINT_ON_RESIZE)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(wxSize(300, 130));
        Bind(wxEVT_PAINT, &PowerChartPanel::onPaint, this);
        Bind(wxEVT_MOUSEWHEEL, &PowerChartPanel::onWheel, this);
    }
    void setData(const std::vector<TelemetryPoint>* view,
                 const wxDateTime& from, const wxDateTime& to)
    {
        view_ = view; from_ = from; to_ = to; Refresh();
    }
private:
    void onWheel(wxMouseEvent& e) {
        wxMouseEvent copy(e);
        wxPostEvent(GetParent(), copy);
    }
    void onPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        const wxSize sz = GetClientSize();
        const int W = sz.x, H = sz.y;
        if (W <= 0 || H <= 0) return;
        dc.SetBackground(wxBrush(*wxWHITE)); dc.Clear();
        const int padL = 55, padR = 60, padT = 20, padB = 22;
        wxRect plot(padL, padT, W - padL - padR, H - padT - padB);
        if (plot.width <= 10 || plot.height <= 10) return;
        dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(kPowerColour);
        dc.DrawText(wxT("Мощность, % (средняя за столбец времени)"), plot.x, 3);
        auto yFor = [&](double pct) {
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            return plot.y + plot.height - static_cast<int>(pct / 100.0 * plot.height);
        };
        for (int v : {0, 50, 100}) {
            int y = yFor(v);
            dc.SetPen(wxPen(v == 50 ? wxColour(225,225,225) : wxColour(120,120,120), 1));
            dc.DrawLine(plot.x, y, plot.x + plot.width, y);
            wxString t = wxString::Format("%d", v);
            wxSize ts = dc.GetTextExtent(t);
            dc.SetTextForeground(kPowerColour);
            dc.DrawText(t, plot.x + plot.width + 7, y - ts.y / 2);
        }
        dc.SetPen(wxPen(wxColour(120,120,120),1)); dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(plot);
        if (!view_ || view_->empty()) {
            dc.SetTextForeground(wxColour(150,150,150));
            dc.DrawText(wxT("Нет данных за выбранный интервал"), plot.x + 10, plot.y + plot.height / 2 - 8);
            return;
        }
        time_t tFrom = from_.GetTicks(), tTo = to_.GetTicks();
        double span = static_cast<double>(tTo - tFrom); if (span <= 0) span = 1.0;
        auto xFor = [&](const wxString& iso) -> int {
            wxDateTime t = parseIso(iso.ToStdString());
            if (!t.IsValid()) return plot.x;
            double frac = static_cast<double>(t.GetTicks() - tFrom) / span;
            if (frac < 0) frac = 0;
            if (frac > 1) frac = 1;
            return plot.x + static_cast<int>(frac * plot.width);
        };
        std::vector<double> sum(plot.width, 0.0);
        std::vector<int> cnt(plot.width, 0);
        for (const auto& p : *view_) {
            if (!p.has_output) continue;
            int x = xFor(wxString::FromUTF8(p.created_at)) - plot.x;
            if (x < 0) x = 0;
            if (x >= plot.width) x = plot.width - 1;
            sum[x] += p.output / 10.0; ++cnt[x];
        }
        dc.SetPen(wxPen(wxColour(170,110,200),1));
        dc.SetBrush(wxBrush(wxColour(205,170,225)));
        for (int x = 0; x < plot.width; ++x) if (cnt[x] > 0) {
            int y = yFor(sum[x] / cnt[x]);
            dc.DrawRectangle(plot.x + x, y, 1, plot.y + plot.height - y);
        }
        dc.SetPen(wxPen(kPowerColour, 2));
        wxPoint prev; bool have = false;
        for (int x = 0; x < plot.width; ++x) if (cnt[x] > 0) {
            wxPoint pt(plot.x + x, yFor(sum[x] / cnt[x]));
            if (have) dc.DrawLine(prev, pt);
            prev = pt; have = true;
        }
        dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(wxColour(60,60,60));
        for (int i = 0; i <= 4; ++i) {
            time_t t = tFrom + static_cast<time_t>(span * i / 4.0);
            wxString tstr = wxDateTime(t).Format("%H:%M");
            wxSize ts = dc.GetTextExtent(tstr);
            int x = plot.x + plot.width * i / 4;
            dc.DrawText(tstr, x - ts.x / 2, plot.y + plot.height + 4);
        }
    }
    const std::vector<TelemetryPoint>* view_ = nullptr;
    wxDateTime from_, to_;
};

// ============================================================
//  OverviewPanel
// ============================================================
class OverviewPanel : public wxPanel {
public:
    explicit OverviewPanel(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(-1, 60),
                  wxFULL_REPAINT_ON_RESIZE)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(wxSize(300, 60));
        SetToolTip("Синий ползунок — окно просмотра. Тяните его или кликните по полосе.");
        Bind(wxEVT_PAINT,               &OverviewPanel::onPaint, this);
        Bind(wxEVT_LEFT_DOWN,           &OverviewPanel::onLeftDown, this);
        Bind(wxEVT_MOTION,              &OverviewPanel::onMotion, this);
        Bind(wxEVT_LEFT_UP,             &OverviewPanel::onLeftUp, this);
        Bind(wxEVT_LEAVE_WINDOW,        &OverviewPanel::onLeave, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST,  &OverviewPanel::onCaptureLost, this);
    }

    void setData(const std::vector<TelemetryPoint>* overview,
                 const wxDateTime& fullStart,
                 const wxDateTime& fullEnd,
                 const wxDateTime& windowStart,
                 const wxDateTime& windowEnd)
    {
        overview_   = overview;
        fullStart_  = fullStart;
        fullEnd_    = fullEnd;
        windowStart_ = windowStart;
        windowEnd_  = windowEnd;
        Refresh();
        Update();
    }

private:
    // Ползунок окна просмотра — постоянного размера (в пикселях экрана),
    // не зависит ни от масштаба, ни от длины периода «С–По».
    static const int kThumbW = 46;
    static const int kThumbH = 22;
    static const int kEdge   = 4;   // поля трека слева и справа

    int xForTime(const wxDateTime& t, int W) const {
        if (!fullStart_.IsValid() || !fullEnd_.IsValid()) return 0;
        double span = static_cast<double>(fullEnd_.GetTicks() - fullStart_.GetTicks());
        if (span <= 0) span = 1.0;
        double frac = (static_cast<double>(t.GetTicks() - fullStart_.GetTicks())) / span;
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;
        return 4 + static_cast<int>(frac * (W - 8));
    }

    wxDateTime timeForX(int x, int W) const {
        if (!fullStart_.IsValid() || !fullEnd_.IsValid()) return fullStart_;
        double frac = static_cast<double>(x - 4) / (W - 8);
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;
        time_t span = fullEnd_.GetTicks() - fullStart_.GetTicks();
        return fullStart_ + wxTimeSpan::Seconds(static_cast<long>(frac * span));
    }

    // X-координата центра ползунка = середина окна просмотра.
    // Ползунок не даём вылезти за пределы полосы.
    int thumbCenterX(int W) const {
        wxDateTime center;
        if (windowStart_.IsValid() && windowEnd_.IsValid()) {
            const long half = (windowEnd_ - windowStart_).GetSeconds().ToLong() / 2;
            center = windowStart_ + wxTimeSpan::Seconds(half);
        } else {
            return W / 2;
        }
        int x = xForTime(center, W);
        const int minX = kEdge + kThumbW / 2;
        const int maxX = W - kEdge - kThumbW / 2;
        if (maxX < minX) return W / 2;
        if (x < minX) x = minX;
        if (x > maxX) x = maxX;
        return x;
    }

    void onPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxSize sz = GetClientSize();
        int W = sz.x, H = sz.y;
        if (W <= 0 || H <= 0) return;

        dc.SetBackground(wxBrush(wxColour(245, 245, 250)));
        dc.Clear();

        dc.SetPen(wxPen(wxColour(200, 200, 200), 1));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(0, 0, W, H);

        if (!overview_ || overview_->empty()) {
            dc.SetTextForeground(wxColour(150, 150, 150));
            dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL));
            dc.DrawText("Обзор: нет данных", 10, 10);
        } else {
            // Ось температуры фиксированная: 0..1300 °C
            const double mn = kGraphTempMin;
            const double mx = kGraphTempMax;

            dc.SetPen(wxPen(wxColour(200, 80, 80), 1));
            bool first = true;
            int prevX = 0, prevY = 0;

            for (const auto& p : *overview_) {
                wxDateTime t = parseIso(p.created_at);
                int x = xForTime(t, W);

                double norm = (p.temp - mn) / (mx - mn);
                if (norm < 0) norm = 0;
                if (norm > 1) norm = 1;
                int y = H - 4 - static_cast<int>(norm * (H - 8));

                if (!first) {
                    dc.DrawLine(prevX, prevY, x, y);
                }
                prevX = x; prevY = y;
                first = false;
            }
        }

        // Ползунок окна просмотра (всегда один и тот же размер)
        if (windowStart_.IsValid() && windowEnd_.IsValid()) {
            const int cx = thumbCenterX(W);
            const int cy = H / 2;

            // тонкая риска — середина окна
            dc.SetPen(wxPen(wxColour(120, 150, 220), 1));
            dc.DrawLine(cx, 2, cx, H - 2);

            const int x1 = cx - kThumbW / 2;
            const int y1 = cy - kThumbH / 2;
            dc.SetPen(wxPen(wxColour(42, 88, 175), 2));
            dc.SetBrush(wxBrush(wxColour(74, 124, 216)));
            dc.DrawRoundedRectangle(x1, y1, kThumbW, kThumbH, kThumbH / 2);

            // три насечки
            dc.SetPen(wxPen(wxColour(240, 245, 255), 2));
            for (int dx = -9; dx <= 9; dx += 9) {
                dc.DrawLine(cx + dx, cy - 5, cx + dx, cy + 5);
            }
        }
    }

    void onLeftDown(wxMouseEvent& e) {
        wxSize sz = GetClientSize();
        const int W = sz.x, H = sz.y;
        const int cx = thumbCenterX(W);
        const int cy = H / 2;

        const bool onThumb =
            e.GetX() >= cx - kThumbW / 2 && e.GetX() <= cx + kThumbW / 2 &&
            e.GetY() >= cy - kThumbH / 2 && e.GetY() <= cy + kThumbH / 2;

        if (onThumb) {
            // Тянем за ползунок: запоминаем, за какую его точку взялись,
            // чтобы окно не «прыгнуло» на курсор.
            grabOffset_ = e.GetX() - cx;
        } else {
            // Клик по полосе — перейти к этому времени.
            grabOffset_ = 0;
            postSeek(e.GetX(), W);
        }

        dragging_ = true;
        if (!HasCapture()) CaptureMouse();
    }

    void onMotion(wxMouseEvent& e) {
        wxSize sz = GetClientSize();
        if (!dragging_) {
            // Курсор-рука над ползунком
            const int cx = thumbCenterX(sz.x);
            const int cy = sz.y / 2;
            const bool onThumb =
                e.GetX() >= cx - kThumbW / 2 && e.GetX() <= cx + kThumbW / 2 &&
                e.GetY() >= cy - kThumbH / 2 && e.GetY() <= cy + kThumbH / 2;
            SetCursor(wxCursor(onThumb ? wxCURSOR_HAND : wxCURSOR_ARROW));
            return;
        }
        if (!e.LeftIsDown()) return;
        postSeek(e.GetX() - grabOffset_, sz.x);
    }

    void postSeek(int x, int W) {
        wxDateTime t = timeForX(x, W);
        wxCommandEvent evt(EVT_OVERVIEW_SEEK);
        evt.SetExtraLong(static_cast<long>(t.GetTicks()));
        wxPostEvent(GetParent(), evt);
    }

    void onLeftUp(wxMouseEvent&) {
        dragging_ = false;
        if (HasCapture()) ReleaseMouse();
        SetCursor(wxCursor(wxCURSOR_ARROW));
    }

    void onLeave(wxMouseEvent&) {
        if (!dragging_) SetCursor(wxCursor(wxCURSOR_ARROW));
    }

    void onCaptureLost(wxMouseCaptureLostEvent&) {
        dragging_ = false;
    }

    const std::vector<TelemetryPoint>* overview_ = nullptr;
    wxDateTime fullStart_, fullEnd_, windowStart_, windowEnd_;
    bool dragging_ = false;
    int  grabOffset_ = 0;
};

// ============================================================
//  TelemetryDialog
// ============================================================
TelemetryDialog::TelemetryDialog(wxWindow* parent,
                                 TelemetryRepository& repo,
                                 Database& db,
                                 int deviceId,
                                 const wxString& deviceName)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("Телеметрия: %s (печь %d)", deviceName, deviceId),
               wxDefaultPosition, wxSize(1200, 750),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , db_(db)
    , deviceId_(deviceId)
    , deviceName_(deviceName)
{
    // По умолчанию — последний час: иначе оператор видел только свежий
    // хвост и думал, что истории нет. Масштаб при открытии подхватываем
    // из настроек, если он больше старого значения по умолчанию (10 мин).
    int windowMin = 60;
    int tempMax = 1300;
    bool showPower = true;
    if (App* app = dynamic_cast<App*>(wxTheApp)) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg)) {
            if (cfg.telemetry_scale > 10) windowMin = cfg.telemetry_scale;
            if (cfg.telemetry_temp_max > 0) tempMax = cfg.telemetry_temp_max;
            showPower = cfg.telemetry_show_power;
        }
    }

    int scaleIndex = 0;
    for (int i = 0; i < kScaleCount; ++i)
        if (kScaleMinutes[i] == windowMin) { scaleIndex = i; break; }
    windowMinutes_ = kScaleMinutes[scaleIndex];
    int tempScaleIndex = kTempScaleCount - 1;
    for (int i = 0; i < kTempScaleCount; ++i)
        if (kTempScaleMax[i] == tempMax) { tempScaleIndex = i; break; }
    tempMax_ = kTempScaleMax[tempScaleIndex];

    rangeTo_   = wxDateTime::Now();
    rangeFrom_ = rangeTo_ - wxTimeSpan::Minutes(
                     windowMinutes_ > 60 ? windowMinutes_ : 60);
    viewEnd_   = rangeTo_;

    createControls();
    if (powerCheck_) {
        powerCheck_->SetValue(showPower);
        updatePowerVisibility();
    }
    scaleChoice_->SetSelection(scaleIndex);
    tempScaleChoice_->SetSelection(tempScaleIndex);
    chart_->setTempMax(tempMax_);
    setRangeControls(rangeFrom_, rangeTo_);
    applyRange();

    timer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, &TelemetryDialog::onTimer, this);
    timer_->Start(2000);

    WindowState::attach(this, "dlg.telemetry",
                        wxSize(1200, 750), wxSize(800, 500));
    HelpManager::bindF1(this, "telemetry");
}

TelemetryDialog::~TelemetryDialog() {
    if (timer_) timer_->Stop();
}

void TelemetryDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Строка 1: диапазон «С»/«По» ---
    wxBoxSizer* range = new wxBoxSizer(wxHORIZONTAL);

    // Пружина слева — прижимает всё вправо.
    range->AddStretchSpacer();

    range->Add(new wxStaticText(this, wxID_ANY, "С:"),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);

    dateFromCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, rangeFrom_,
        wxDefaultPosition, wxSize(110, -1),
        wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    range->Add(dateFromCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);

    timeFromCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, rangeFrom_,
        wxDefaultPosition, wxSize(90, -1));
    range->Add(timeFromCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);

    range->Add(new wxStaticText(this, wxID_ANY, "По:"),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);

    dateToCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, rangeTo_,
        wxDefaultPosition, wxSize(110, -1),
        wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    range->Add(dateToCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);

    timeToCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, rangeTo_,
        wxDefaultPosition, wxSize(90, -1));
    range->Add(timeToCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);

    btnApply_ = new wxButton(this, wxID_ANY, "Применить");
    btnApply_->SetToolTip("Перечитать данные за новый диапазон дат.");
    range->Add(btnApply_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(range, 0, wxEXPAND | wxALL, 8);

    // --- Строка 2: кнопки Рецепты / Сейчас / масштаб / статус ---
    wxBoxSizer* top = new wxBoxSizer(wxHORIZONTAL);

    btnRuns_ = new wxButton(this, wxID_ANY, "Рецепты...");
    btnRuns_->SetToolTip("Выбрать запуск рецепта из журнала. Заполнит диапазон С/По.");
    top->Add(btnRuns_, 0, wxRIGHT, 12);

    btnNow_ = new wxButton(this, wxID_ANY, "Сейчас");
    btnNow_->SetToolTip("Перейти к настоящему времени и включить слежение.");
    top->Add(btnNow_, 0, wxRIGHT, 20);

    top->Add(new wxStaticText(this, wxID_ANY, "Масштаб:"),
             0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    scaleChoice_ = new wxChoice(this, wxID_ANY);
    scaleChoice_->Append("1 мин");
    scaleChoice_->Append("5 мин");
    scaleChoice_->Append("10 мин");
    scaleChoice_->Append("30 мин");
    scaleChoice_->Append("1 час");
    scaleChoice_->Append("3 часа");
    scaleChoice_->Append("6 часов");
    scaleChoice_->Append("10 часов");
    scaleChoice_->Append("24 часа");
    scaleChoice_->SetSelection(2);
    top->Add(scaleChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 14);

    top->Add(new wxStaticText(this, wxID_ANY, "Температура:"),
             0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    tempScaleChoice_ = new wxChoice(this, wxID_ANY);
    for (int i = 0; i < kTempScaleCount; ++i)
        tempScaleChoice_->Append(wxString::Format("0–%d °C", kTempScaleMax[i]));
    tempScaleChoice_->SetToolTip("Верхняя граница шкалы температуры на графике.");
    top->Add(tempScaleChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 14);

    powerCheck_ = new wxCheckBox(this, wxID_ANY, "Мощность");
    powerCheck_->SetValue(true);
    powerCheck_->SetToolTip("Показывать нижнюю панель мощности. Снимите галочку, "
                            "чтобы график температуры занял всю высоту.");
    powerCheck_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) {
        updatePowerVisibility();
        if (App* app = dynamic_cast<App*>(wxTheApp)) {
            SettingsRepository sr(app->db());
            AppSettings cfg;
            if (sr.load(cfg)) {
                cfg.telemetry_show_power = powerCheck_->GetValue();
                sr.save(cfg);
            }
        }
    });
    top->Add(powerCheck_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 14);

    top->AddStretchSpacer();

    statusText_ = new wxStaticText(this, wxID_ANY, "");
    top->Add(statusText_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(top, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // Баннер активного ПИД-теста: «Тестирование» вместо обычной «Работа».
    // Показывается только пока PidTestRegistry сообщает активный тест печи.
    testBanner_ = new wxStaticText(this, wxID_ANY, "");
    {
        wxFont bf = testBanner_->GetFont();
        bf.SetPointSize(10);
        bf.SetWeight(wxFONTWEIGHT_BOLD);
        testBanner_->SetFont(bf);
        testBanner_->SetForegroundColour(wxColour(190, 90, 0));
    }
    testBanner_->Hide();
    v->Add(testBanner_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // --- График ---
    chart_ = new ChartPanel(this);
    v->Add(chart_, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    // Отдельная нижняя панель мощности: импульсы 0/100 % не перекрывают
    // график температуры. Показывается по галочке «Мощность».
    powerChart_ = new PowerChartPanel(this);
    v->Add(powerChart_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    // --- Обзорная полоса ---
    overviewPanel_ = new OverviewPanel(this);
    v->Add(overviewPanel_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
    v->SetItemMinSize(overviewPanel_, -1, 60);
    // --- Кнопка «Закрыть» ---
    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);
    bottom->AddStretchSpacer();
    bottom->Add(new wxButton(this, wxID_CANCEL, "Закрыть"), 0);
    v->Add(bottom, 0, wxEXPAND | wxALL, 8);

    SetSizer(v);
    updatePowerVisibility();
    Layout();

    Bind(wxEVT_CHOICE,       &TelemetryDialog::onScaleChanged, this, scaleChoice_->GetId());
    Bind(wxEVT_CHOICE,       &TelemetryDialog::onTempScaleChanged, this, tempScaleChoice_->GetId());
    Bind(wxEVT_BUTTON,       &TelemetryDialog::onApply,        this, btnApply_->GetId());
    Bind(wxEVT_BUTTON,       &TelemetryDialog::onRunsClicked,  this, btnRuns_->GetId());
    Bind(wxEVT_BUTTON,       &TelemetryDialog::onNowClicked,   this, btnNow_->GetId());
    Bind(wxEVT_BUTTON,       &TelemetryDialog::onClose,        this, wxID_CANCEL);
    Bind(wxEVT_MOUSEWHEEL,   &TelemetryDialog::onMouseWheel,   this);
    Bind(EVT_OVERVIEW_SEEK,  &TelemetryDialog::onOverviewClick, this);
}

void TelemetryDialog::setRangeControls(const wxDateTime& from, const wxDateTime& to) {
    dateFromCtrl_->SetValue(from);
    timeFromCtrl_->SetValue(from);
    dateToCtrl_->SetValue(to);
    timeToCtrl_->SetValue(to);
}

wxDateTime TelemetryDialog::getRangeFrom() const {
    wxDateTime from = dateFromCtrl_->GetValue();
    wxDateTime time = timeFromCtrl_->GetValue();
    from.SetHour(time.GetHour());
    from.SetMinute(time.GetMinute());
    from.SetSecond(time.GetSecond());
    return from;
}

wxDateTime TelemetryDialog::getRangeTo() const {
    wxDateTime to = dateToCtrl_->GetValue();
    wxDateTime time = timeToCtrl_->GetValue();
    to.SetHour(time.GetHour());
    to.SetMinute(time.GetMinute());
    to.SetSecond(time.GetSecond());
    return to;
}

bool TelemetryDialog::isLiveRange() const {
    // «По» близко к now (в пределах 60 секунд) и окно прижато к концу периода:
    // если оператор сдвинул окно хоть на секунду назад, слежение отключается.
    wxDateTime now = wxDateTime::Now();
    if ((now - rangeTo_).GetSeconds() >= 60) return false;
    return viewEnd_.IsValid() && viewEnd_.GetTicks() == rangeTo_.GetTicks();
}

wxTimeSpan TelemetryDialog::effectiveWindow() const {
    wxTimeSpan win = wxTimeSpan::Minutes(windowMinutes_);
    const wxTimeSpan period = rangeTo_ - rangeFrom_;
    if (win > period) win = period;
    return win;
}

void TelemetryDialog::clampViewEnd() {
    if (!viewEnd_.IsValid()) viewEnd_ = rangeTo_;
    if (viewEnd_ > rangeTo_) viewEnd_ = rangeTo_;
    const wxDateTime minEnd = rangeFrom_ + effectiveWindow();
    if (viewEnd_ < minEnd) viewEnd_ = minEnd;
}

wxDateTime TelemetryDialog::viewFrom() const {
    const wxDateTime to = viewEnd_.IsValid() ? viewEnd_ : rangeTo_;
    wxDateTime from = to - wxTimeSpan::Minutes(windowMinutes_);
    if (from < rangeFrom_) from = rangeFrom_;
    return from;
}

void TelemetryDialog::applyRange(bool resetView) {
    rangeFrom_ = getRangeFrom();
    rangeTo_   = getRangeTo();

    if (rangeFrom_ >= rangeTo_) {
        wxMessageBox("Дата «С» должна быть раньше даты «По».",
                     "Ошибка диапазона", wxOK | wxICON_WARNING, this);
        return;
    }

    data_.clear();
    if (!repo_.loadRange(deviceId_, toIso(rangeFrom_), toIso(rangeTo_),
                         500000, data_)) {
        wxMessageBox("Не удалось загрузить телеметрию:\n"
                     + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
    }

    // Сортируем один раз при загрузке: при движении окна rebuildView()
    // больше не пересортировывает весь массив.
    std::sort(data_.begin(), data_.end(),
              [](const TelemetryPoint& a, const TelemetryPoint& b) {
                  return a.created_at < b.created_at;
              });

    if (!data_.empty()) {
        lastLoadedTime_ = parseIso(data_.back().created_at);
    } else {
        lastLoadedTime_ = rangeFrom_;
    }

    if (resetView || !viewEnd_.IsValid()) viewEnd_ = rangeTo_;
    clampViewEnd();

    rebuildOverview();
    rebuildView();
    updateNavigation();
}

void TelemetryDialog::loadIncremental() {
    if (!isLiveRange()) return;
    if (!lastLoadedTime_.IsValid()) return;

    wxDateTime from = lastLoadedTime_ + wxTimeSpan::Seconds(1);
    wxDateTime to   = wxDateTime::Now();
    if (from >= to) return;

    std::vector<TelemetryPoint> fresh;
    if (!repo_.loadRange(deviceId_, toIso(from), toIso(to), 100000, fresh)) return;
    if (fresh.empty()) return;

    for (auto& p : fresh) {
        data_.push_back(std::move(p));
    }
    lastLoadedTime_ = parseIso(data_.back().created_at);

    // Сдвигаем «По» к now
    rangeTo_ = wxDateTime::Now();
    viewEnd_ = rangeTo_;   // слежение: окно идёт за правым краем периода
    setRangeControls(rangeFrom_, rangeTo_);
}

void TelemetryDialog::rebuildView() {
    view_.clear();

    const wxDateTime to = viewEnd_.IsValid() ? viewEnd_ : rangeTo_;
    if (data_.empty()) {
        if (chart_) chart_->setData(&view_, viewFrom(), to);
        if (powerChart_) powerChart_->setData(&view_, viewFrom(), to);
        return;
    }

    wxDateTime from = viewFrom();

    std::vector<TelemetryPoint> filtered;
    filtered.reserve(1500);
    for (const auto& p : data_) {
        wxDateTime t = parseIso(p.created_at);
        if (t >= from && t <= to) {
            filtered.push_back(p);
        }
    }

    const size_t maxPoints = 1500;
    if (filtered.size() <= maxPoints) {
        view_ = std::move(filtered);
    } else {
        long totalSec = static_cast<long>(windowMinutes_) * 60;
        long bucketSec = totalSec / static_cast<long>(maxPoints);
        if (bucketSec < 1) bucketSec = 1;

        auto bucketKey = [&](const wxDateTime& t) -> long {
            return static_cast<long>(t.GetTicks() / bucketSec);
        };

        long curKey = bucketKey(parseIso(filtered[0].created_at));
        double sumT = 0, sumS = 0, sumO = 0, sumTgt = 0;
        int cnt = 0, cntS = 0, cntO = 0, cntTgt = 0;
        wxDateTime bucketStart = parseIso(filtered[0].created_at);

        auto flush = [&]() {
            if (cnt == 0) return;
            TelemetryPoint p;
            p.device_id  = deviceId_;
            p.created_at = toIso(bucketStart);
            p.temp       = sumT / cnt;
            p.has_setpoint = cntS > 0;
            if (cntS > 0) p.setpoint = sumS / cntS;
            p.has_output   = cntO > 0;
            if (cntO > 0) p.output = static_cast<int>(sumO / cntO);
            p.has_target_setpoint = cntTgt > 0;
            if (cntTgt > 0) p.target_setpoint = sumTgt / cntTgt;
            // Целевая уставка в bucket уже отобрана как «только Работа»,
            // поэтому помечаем агрегат как рабочий — иначе повторная проверка
            // режима спрятала бы корректную уставку.
            p.has_mode = true;
            p.mode = (cntTgt > 0) ? 1 : 0;
            view_.push_back(std::move(p));
            sumT = sumS = sumO = sumTgt = 0;
            cnt = cntS = cntO = cntTgt = 0;
        };

        for (const auto& p : filtered) {
            wxDateTime t = parseIso(p.created_at);
            long key = bucketKey(t);
            if (key != curKey) {
                flush();
                curKey = key;
                bucketStart = t;
            }
            sumT += p.temp;
            if (p.has_setpoint) { sumS += p.setpoint; ++cntS; }
            if (p.has_output)   { sumO += p.output;   ++cntO; }
            if (showTargetSetpoint(p)) { sumTgt += p.target_setpoint; ++cntTgt; }
            ++cnt;
        }
        flush();
    }

    if (chart_) chart_->setData(&view_, from, to);
    if (powerChart_) powerChart_->setData(&view_, from, to);
}

void TelemetryDialog::updatePowerVisibility() {
    if (!powerChart_ || !powerCheck_) return;
    const bool show = powerCheck_->GetValue();
    powerChart_->Show(show);
    // При видимой нижней панели подписи времени рисуются под ней;
    // иначе они возвращаются под основной график.
    if (chart_) chart_->setDrawXLabels(!show);
    Layout();
}

void TelemetryDialog::rebuildOverview() {
    overview_.clear();
    if (data_.empty()) {
        updateOverviewWindow();
        return;
    }

    // Трек обзорной полосы — весь период «С–По», даже если данные есть
    // только в его части: тогда ползунок честно показывает положение окна.
    long totalSec = (rangeTo_ - rangeFrom_).GetSeconds().ToLong();
    if (totalSec < 1) totalSec = 1;
    long bucketSec = totalSec / 1000;
    if (bucketSec < 1) bucketSec = 1;

    auto bucketKey = [&](const wxDateTime& t) -> long {
        return static_cast<long>(t.GetTicks() / bucketSec);
    };

    long curKey = bucketKey(parseIso(data_[0].created_at));
    double sumT = 0;
    int cnt = 0;
    wxDateTime bucketStart = parseIso(data_[0].created_at);

    auto flush = [&]() {
        if (cnt == 0) return;
        TelemetryPoint p;
        p.device_id  = deviceId_;
        p.created_at = toIso(bucketStart);
        p.temp       = sumT / cnt;
        p.setpoint   = 0;
        p.output     = 0;
        p.has_setpoint = false;
        p.has_output   = false;
        p.has_target_setpoint = false;
        overview_.push_back(std::move(p));
        sumT = 0; cnt = 0;
    };

    for (const auto& p : data_) {
        wxDateTime t = parseIso(p.created_at);
        long key = bucketKey(t);
        if (key != curKey) {
            flush();
            curKey = key;
            bucketStart = t;
        }
        sumT += p.temp;
        ++cnt;
    }
    flush();

    updateOverviewWindow();
}

void TelemetryDialog::updateOverviewWindow() {
    if (!overviewPanel_) return;
    overviewPanel_->setData(overview_.empty() ? nullptr : &overview_,
                            rangeFrom_, rangeTo_, viewFrom(), viewEnd_);
}

void TelemetryDialog::centerViewAt(const wxDateTime& center) {
    const wxTimeSpan win  = effectiveWindow();
    const wxTimeSpan half = wxTimeSpan::Seconds(win.GetSeconds().ToLong() / 2);
    const wxDateTime minCenter = rangeFrom_ + win - half;
    const wxDateTime maxCenter = rangeTo_ - half;

    if (center >= minCenter && center <= maxCenter) {
        viewEnd_ = center + half;
        clampViewEnd();
        rebuildView();
        updateOverviewWindow();
        updateNavigation();
        return;
    }

    // Окно уже не может сдвинуться внутри периода (упёрлось в край или
    // занимает весь период) — тянем период за собой и догружаем данные.
    const wxTimeSpan shift = (center < minCenter) ? (center - minCenter)
                                                   : (center - maxCenter);
    rangeFrom_ += shift;
    rangeTo_   += shift;
    viewEnd_    = center + half;
    setRangeControls(rangeFrom_, rangeTo_);
    applyRange(false);
}

void TelemetryDialog::updateNavigation() {
    if (!statusText_) return;
    updateTestBanner();

    const wxDateTime from = viewFrom();
    const wxDateTime to   = viewEnd_.IsValid() ? viewEnd_ : rangeTo_;
    wxString toText = to.Format("%d.%m %H:%M");
    if (from.Format("%d.%m") == to.Format("%d.%m"))
        toText = to.Format("%H:%M");

    wxString s = wxString::Format(
        "Точек: %d   Показано: %s – %s   %s",
        static_cast<int>(view_.size()),
        from.Format("%d.%m %H:%M"),
        toText,
        isLiveRange() ? "[live]" : "");
    statusText_->SetLabel(s);
}

void TelemetryDialog::updateTestBanner() {
    if (!testBanner_) return;
    const int testNo = PidTestRegistry::activeTestNo(deviceId_);
    const auto phase = PidTestRegistry::activePhase(deviceId_);
    const bool testing = testNo > 0;
    const bool preheating = phase == PidTestRegistry::Preheating;
    const wxString label = testing
        ? (preheating
            ? wxString("ПРОГРЕВ — предварительный нагрев перед калибровкой ПИД")
            : wxString::Format("КАЛИБРОВКА ПИД — идёт калибровка №%d", testNo))
        : wxString();
    if (testBanner_->GetLabel() != label) testBanner_->SetLabel(label);
    if (testBanner_->IsShown() != testing) {
        testBanner_->Show(testing);
        Layout();
    }
    const wxString title = testing
        ? (preheating
            ? wxString::Format("Телеметрия: %s (печь %d) — ПРОГРЕВ", deviceName_, deviceId_)
            : wxString::Format("Телеметрия: %s (печь %d) — КАЛИБРОВКА ПИД", deviceName_, deviceId_))
        : wxString::Format("Телеметрия: %s (печь %d)", deviceName_, deviceId_);
    if (GetTitle() != title) SetTitle(title);
}

void TelemetryDialog::onScaleChanged(wxCommandEvent&) {
    int sel = scaleChoice_->GetSelection();
    if (sel < 0 || sel >= kScaleCount) sel = 2;
    windowMinutes_ = kScaleMinutes[sel];

    // Сохраняем масштаб
    App* app = dynamic_cast<App*>(wxTheApp);
    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg)) {
            cfg.telemetry_scale = windowMinutes_;
            sr.save(cfg);
        }
    }

    // Если выбранное окно шире загруженного диапазона, расширяем его
    // (сдвигаем «С» назад) и перечитываем данные. Иначе viewFrom() обрежет
    // окно по «С», и график останется прежним — выглядит как «не перерисовало».
    const wxDateTime needFrom = rangeTo_ - wxTimeSpan::Minutes(windowMinutes_);
    if (needFrom < rangeFrom_) {
        rangeFrom_ = needFrom;
        setRangeControls(rangeFrom_, rangeTo_);
        applyRange();   // загрузит данные и перестроит обзор, вид и статус
        return;
    }

    // Масштаб меняет только ширину окна; его правый край остаётся на месте.
    clampViewEnd();
    rebuildView();
    updateOverviewWindow();
    updateNavigation();
}

void TelemetryDialog::onTempScaleChanged(wxCommandEvent&) {
    int sel = tempScaleChoice_->GetSelection();
    if (sel < 0 || sel >= kTempScaleCount) sel = kTempScaleCount - 1;
    tempMax_ = kTempScaleMax[sel];
    if (chart_) chart_->setTempMax(tempMax_);

    App* app = dynamic_cast<App*>(wxTheApp);
    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg)) {
            cfg.telemetry_temp_max = tempMax_;
            sr.save(cfg);
        }
    }
}

void TelemetryDialog::onApply(wxCommandEvent&) {
    applyRange();
}

void TelemetryDialog::onRunsClicked(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    int depth = 30;
    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg) && cfg.history_depth_days > 0)
            depth = cfg.history_depth_days;
    }

    SelectRunDialog dlg(this, db_, deviceId_, depth);
    if (dlg.ShowModal() != wxID_OK) return;

    setRangeControls(dlg.selectedFrom(), dlg.selectedTo());
    applyRange();
}

void TelemetryDialog::onNowClicked(wxCommandEvent&) {
    rangeTo_   = wxDateTime::Now();
    // Окно — текущий масштаб, а не жёсткие 10 минут
    rangeFrom_ = rangeTo_ - wxTimeSpan::Minutes(windowMinutes_);
    setRangeControls(rangeFrom_, rangeTo_);
    applyRange();
}

void TelemetryDialog::onTimer(wxTimerEvent&) {
    updateTestBanner();
    if (!isLiveRange()) return;
    loadIncremental();
    rebuildOverview();
    rebuildView();
    updateNavigation();
}

void TelemetryDialog::onMouseWheel(wxMouseEvent& e) {
    int delta = e.GetWheelRotation();
    if (delta == 0) return;

    if (e.ControlDown()) {
        // Ctrl+колесо: сменить масштаб
        int cur = scaleChoice_->GetSelection();
        if (cur == wxNOT_FOUND) cur = 2;

        if (delta > 0 && cur < kScaleCount - 1) ++cur;
        else if (delta < 0 && cur > 0) --cur;
        else return;

        scaleChoice_->SetSelection(cur);
        wxCommandEvent dummy;
        onScaleChanged(dummy);
        return;
    }

    // Обычное колесо: двигаем окно внутри периода «С–По».
    // Пока окно помещается в период — только перерисовка, без запроса к базе.
    long stepMin = windowMinutes_ / 10;
    if (stepMin < 1) stepMin = 1;

    const wxTimeSpan span   = wxTimeSpan::Minutes(delta > 0 ? stepMin : -stepMin);
    const wxTimeSpan win    = effectiveWindow();
    const wxDateTime minEnd = rangeFrom_ + win;
    const wxDateTime newEnd = viewEnd_ + span;

    if (newEnd >= minEnd && newEnd <= rangeTo_) {
        viewEnd_ = newEnd;
        clampViewEnd();
        rebuildView();
        updateOverviewWindow();
        updateNavigation();
        return;
    }

    // Упёрлись в край периода — сдвигаем период вместе с окном и догружаем данные.
    wxTimeSpan shift;
    if (newEnd < minEnd)
        shift = newEnd - minEnd;
    else
        shift = newEnd - rangeTo_;
    rangeFrom_ += shift;
    rangeTo_   += shift;
    viewEnd_    = newEnd;
    setRangeControls(rangeFrom_, rangeTo_);
    applyRange(false);
}

void TelemetryDialog::onOverviewClick(wxCommandEvent& e) {
    time_t t = static_cast<time_t>(e.GetExtraLong());
    centerViewAt(wxDateTime(t));
}

void TelemetryDialog::onClose(wxCommandEvent&) {
    if (timer_) timer_->Stop();
    EndModal(wxID_OK);
}
