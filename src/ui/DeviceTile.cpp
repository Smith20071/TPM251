#include "ui/DeviceTile.h"
#include <wx/dcbuffer.h>
#include <wx/datetime.h>

wxDEFINE_EVENT(EVT_TILE_TELEMETRY_CLICKED, wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_LOAD_CLICKED,      wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_START_CLICKED,     wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_STOP_CLICKED,      wxCommandEvent);

namespace {

const wxColour kGreen ( 50, 180,  50);
const wxColour kYellow(230, 180,  30);
const wxColour kGray  (160, 160, 160);
const wxColour kRed   (200,  50,  50);
const wxColour kBlue  ( 80,  80, 200);

wxString modeText(int mode) {
    switch (mode) {
    case 0: return "Стоп";
    case 1: return "Работа";
    case 2: return "Авария";
    case 3: return "Завершено";
    case 4: return "Автонастройка";
    case 5: return "Ожидание АНР";
    case 6: return "АНР готово";
    case 7: return "Настройка";
    default: return wxString::Format("Режим %d", mode);
    }
}

wxColour modeColor(int mode) {
    switch (mode) {
    case 1: return kGreen;
    case 2: return kRed;
    case 3: return kBlue;
    default: return wxColour(80, 80, 80);
    }
}

} // namespace

// ============================================================
//  Конструктор
// ============================================================
DeviceTile::DeviceTile(wxWindow* parent, int deviceId)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
              wxFULL_REPAINT_ON_RESIZE)
    , deviceId_(deviceId)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(wxSize(200, 280));

    btnLoad_  = new wxButton(this, wxID_ANY, "Загрузить");
    btnStart_ = new wxButton(this, wxID_ANY, "Старт");
    btnStop_  = new wxButton(this, wxID_ANY, "Стоп");

    wxFont f = btnLoad_->GetFont();
    f.SetPointSize(8);
    btnLoad_->SetFont(f);
    btnStart_->SetFont(f);
    btnStop_->SetFont(f);

    btnLoad_->Enable(false);
    btnStart_->Enable(false);
    btnStop_->Enable(false);

    Bind(wxEVT_PAINT,         &DeviceTile::onPaint,     this);
    Bind(wxEVT_LEFT_DOWN,     &DeviceTile::onLeftDown,  this);
    Bind(wxEVT_SIZE,          &DeviceTile::onSize,      this);
    btnLoad_->Bind (wxEVT_BUTTON, &DeviceTile::onLoadBtn,  this);
    btnStart_->Bind(wxEVT_BUTTON, &DeviceTile::onStartBtn, this);
    btnStop_->Bind (wxEVT_BUTTON, &DeviceTile::onStopBtn,  this);

    layoutButtons();
}

// ============================================================
//  Внешние сеттеры
// ============================================================
void DeviceTile::setState(const DeviceState& state) {
    state_ = state;

    // Добавляем точку в историю, если есть время и связь
    if (state.connected && !state.lastUpdate.empty()) {
        wxDateTime t;
        t.ParseFormat(wxString::FromUTF8(state.lastUpdate),
                      "%Y-%m-%d %H:%M:%S");
        if (t.IsValid()) {
            // Добавляем, если температура изменилась
            // или прошло ≥ 1 секунды с последней точки
            bool add = history_.empty();
            if (!add) {
                const auto& back = history_.back();
                add = (back.second != state.temperature) ||
                      ((t - back.first).GetSeconds() >= 1);
            }
            if (add) {
                history_.push_back(std::make_pair(t, state.temperature));
            }
        }
    }

    // Удаляем точки старше 1 часа
    if (!history_.empty()) {
        wxDateTime cutoff = wxDateTime::Now() - wxTimeSpan::Minutes(kHistoryMinutes);
        while (!history_.empty() && history_.front().first < cutoff) {
            history_.pop_front();
        }
    }

    // Кнопки
    bool ok      = state_.connected;
    bool stop    = ok && (state_.mode == 0);
    bool running = ok && (state_.mode == 1);

    btnLoad_->Enable(stop);
    btnStart_->Enable(stop && !state_.activeSteps.empty());
    btnStop_->Enable(running);

    Refresh();
}

void DeviceTile::setDeviceName(const wxString& name) {
    deviceName_ = name;
    Refresh();
}

// ============================================================
//  Компоновка кнопок (прибиты к низу)
// ============================================================
void DeviceTile::onSize(wxSizeEvent& e) {
    layoutButtons();
    e.Skip();
}

void DeviceTile::layoutButtons() {
    wxSize sz = GetClientSize();
    int W = sz.x, H = sz.y;
    if (W <= 0 || H <= 0) return;

    int pad       = 6;
    int btnH      = 24;
    int gap       = 4;
    int btnW      = (W - pad * 2 - gap * 2) / 3;
    int y         = H - pad - btnH;

    btnLoad_ ->SetSize(pad,                 y, btnW, btnH);
    btnStart_->SetSize(pad + btnW + gap,    y, btnW, btnH);
    btnStop_ ->SetSize(pad + (btnW+gap)*2,  y, btnW, btnH);
}

// ============================================================
//  Обработчики
// ============================================================
void DeviceTile::onLeftDown(wxMouseEvent& e) {
    if (graphRect_.Contains(e.GetPosition())) {
        wxCommandEvent evt(EVT_TILE_TELEMETRY_CLICKED);
        evt.SetInt(deviceId_);
        evt.SetEventObject(this);
        wxPostEvent(GetParent(), evt);
    }
    e.Skip();
}

void DeviceTile::onLoadBtn(wxCommandEvent&) {
    wxCommandEvent evt(EVT_TILE_LOAD_CLICKED);
    evt.SetInt(deviceId_);
    evt.SetEventObject(this);
    wxPostEvent(GetParent(), evt);
}

void DeviceTile::onStartBtn(wxCommandEvent&) {
    wxCommandEvent evt(EVT_TILE_START_CLICKED);
    evt.SetInt(deviceId_);
    evt.SetEventObject(this);
    wxPostEvent(GetParent(), evt);
}

void DeviceTile::onStopBtn(wxCommandEvent&) {
    wxCommandEvent evt(EVT_TILE_STOP_CLICKED);
    evt.SetInt(deviceId_);
    evt.SetEventObject(this);
    wxPostEvent(GetParent(), evt);
}

// ============================================================
//  Отрисовка
// ============================================================
void DeviceTile::drawStatusBadge(wxDC& dc, int x, int y, int r) {
    wxDateTime last;
    if (!state_.lastUpdate.empty())
        last.ParseFormat(wxString::FromUTF8(state_.lastUpdate), "%Y-%m-%d %H:%M:%S");

    bool fresh = last.IsValid() &&
                 (wxDateTime::Now() - last).GetSeconds() < 15;

    wxColour c;
    if (!state_.connected) c = kGray;
    else if (fresh)        c = kGreen;
    else                   c = kYellow;

    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(c));
    dc.DrawCircle(x, y, r);
}

void DeviceTile::drawStepDots(wxDC& dc, int x, int y, int w) {
    int n = 5;
    int r = 6;
    int gap = (w - r * 2 * n) / (n - 1);
    if (gap < 4) { gap = 4; r = 5; gap = (w - r * 2 * n) / (n - 1); }

    bool active = (state_.mode == 1);   // идёт работа

    for (int i = 0; i < n; ++i) {
        int cx = x + r + i * (r * 2 + gap);
        int cy = y + r;

        bool hasStep = false;
        for (const auto& s : state_.activeSteps)
            if (s.number == i + 1) { hasStep = true; break; }

        // Кружок шага
        if (hasStep) {
            dc.SetPen(wxPen(wxColour(60, 60, 120), 1));
            dc.SetBrush(wxBrush(wxColour(200, 220, 255)));
        } else {
            dc.SetPen(wxPen(wxColour(180, 180, 180), 1));
            dc.SetBrush(wxBrush(wxColour(240, 240, 240)));
        }
        dc.DrawCircle(cx, cy, r);

        // Номер шага внутри
        dc.SetFont(wxFont(7, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        dc.SetTextForeground(hasStep ? wxColour(40, 40, 100)
                                     : wxColour(150, 150, 150));
        wxString num = wxString::Format("%d", i + 1);
        wxSize ts = dc.GetTextExtent(num);
        dc.DrawText(num, cx - ts.x / 2, cy - ts.y / 2);

        // Светодиод под активным шагом
        if (hasStep && active && state_.step == i + 1) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(kGreen));
            dc.DrawCircle(cx, cy + r + 5, 3);
        }
    }
}

void DeviceTile::drawSparkline(wxDC& dc, const wxRect& rect) {
    if (rect.width <= 0 || rect.height <= 0) return;

    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(wxColour(245, 245, 250)));
    dc.DrawRectangle(rect);

    if (history_.size() < 2) {
        dc.SetPen(wxPen(wxColour(200, 200, 200), 1));
        dc.DrawLine(rect.x, rect.y + rect.height / 2,
                    rect.x + rect.width, rect.y + rect.height / 2);
        return;
    }

    // Временное окно: [now - 60min, now]
    wxDateTime tEnd = wxDateTime::Now();
    wxDateTime tStart = tEnd - wxTimeSpan::Minutes(kHistoryMinutes);
    time_t tFrom = tStart.GetTicks();
    time_t tTo   = tEnd.GetTicks();
    double span  = static_cast<double>(tTo - tFrom);
    if (span <= 0) span = 1.0;

    // Min/max по температуре
    double mn = history_.front().second;
    double mx = mn;
    for (const auto& p : history_) {
        mn = std::min(mn, p.second);
        mx = std::max(mx, p.second);
    }
    if (mx - mn < 1.0) { mn -= 5.0; mx += 5.0; }

    // Прореживание: не больше 1 точки на 2 пикселя ширины
    size_t maxPoints = static_cast<size_t>(rect.width / 2);
    if (maxPoints < 2) maxPoints = 2;
    size_t step = history_.size() / maxPoints;
    if (step < 1) step = 1;

    dc.SetPen(wxPen(wxColour(180, 60, 60), 1));
    wxPoint prev;
    bool have = false;

    for (size_t i = 0; i < history_.size(); i += step) {
        const auto& pt = history_[i];
        double frac = (static_cast<double>(pt.first.GetTicks() - tFrom)) / span;
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;

        double norm = (pt.second - mn) / (mx - mn);
        if (norm < 0) norm = 0;
        if (norm > 1) norm = 1;

        int x = rect.x + static_cast<int>(frac * rect.width);
        int y = rect.y + rect.height - 1
              - static_cast<int>(norm * (rect.height - 2));

        wxPoint p(x, y);
        if (have) dc.DrawLine(prev, p);
        prev = p;
        have = true;
    }

    // Всегда рисуем последнюю точку (правый край), даже если она попала
    // между шагами прореживания
    if (!history_.empty()) {
        const auto& last = history_.back();
        double frac = (static_cast<double>(last.first.GetTicks() - tFrom)) / span;
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;
        double norm = (last.second - mn) / (mx - mn);
        if (norm < 0) norm = 0;
        if (norm > 1) norm = 1;
        int x = rect.x + static_cast<int>(frac * rect.width);
        int y = rect.y + rect.height - 1
              - static_cast<int>(norm * (rect.height - 2));
        if (have) dc.DrawLine(prev, wxPoint(x, y));
    }

    // Подписи min/max и окна
    dc.SetFont(wxFont(6, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_NORMAL));
    dc.SetTextForeground(wxColour(150, 150, 150));
    dc.DrawText(wxString::Format("%.0f", mx), rect.x + 2, rect.y + 1);
    dc.DrawText(wxString::Format("%.0f", mn), rect.x + 2,
                rect.y + rect.height - 9);

    // Подпись «1 час» в правом верхнем углу
    wxString caption = wxString::Format("%d мин", kHistoryMinutes);
    wxSize cs = dc.GetTextExtent(caption);
    dc.DrawText(caption, rect.x + rect.width - cs.x - 3, rect.y + 1);
}

void DeviceTile::onPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    wxSize sz = GetClientSize();
    int W = sz.x, H = sz.y;
    if (W <= 0 || H <= 0) return;

    dc.SetBackground(wxBrush(wxColour(250, 250, 250)));
    dc.Clear();

    dc.SetPen(wxPen(wxColour(200, 200, 200), 1));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRectangle(0, 0, W, H);

    int pad = 6;
    int y = pad;

    // --- Заголовок ---
    dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    dc.SetTextForeground(wxColour(30, 30, 30));
    wxString title = wxString::Format("%d. ", deviceId_);
    title += deviceName_.IsEmpty() ? wxString("Печь") : deviceName_;
    dc.DrawText(title, pad, y);

    drawStatusBadge(dc, W - pad - 6, y + 6, 6);
    y += 20;

    // --- Температура ---
    dc.SetFont(wxFont(20, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    dc.SetTextForeground(state_.connected ? wxColour(20, 20, 20) : kGray);
    wxString tempStr = state_.connected
                     ? wxString::Format("%.1f °C", state_.temperature)
                     : wxString("—");
    wxSize ts = dc.GetTextExtent(tempStr);
    dc.DrawText(tempStr, (W - ts.x) / 2, y);
    y += ts.y + 2;

    // --- Уставка + режим ---
    dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_NORMAL));
    dc.SetTextForeground(wxColour(60, 60, 60));
    wxString sub = wxString::Format("Уст: %.0f  ", state_.setpoint);
    wxSize subSz = dc.GetTextExtent(sub);
    dc.DrawText(sub, (W - subSz.x) / 2 - 30, y);

    dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    dc.SetTextForeground(modeColor(state_.mode));
    wxString mtext = state_.connected ? modeText(state_.mode)
                                      : wxString("Нет связи");
    dc.DrawText(mtext, (W - subSz.x) / 2 + subSz.x - 30 + 10, y);
    y += 16;

    // --- Шаги-точки ---
    drawStepDots(dc, pad, y, W - pad * 2);
    y += 22;

    // --- Программа и шаг ---
    dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_NORMAL));
    dc.SetTextForeground(wxColour(80, 80, 80));
    wxString prog = state_.connected
        ? wxString::Format("Прог: %d   Шаг: %d/5   Шагов: %d",
                           state_.program, state_.step,
                           static_cast<int>(state_.activeSteps.size()))
        : wxString("");
    ts = dc.GetTextExtent(prog);
    dc.DrawText(prog, (W - ts.x) / 2, y);
    y += ts.y + 4;

    // --- График ---
    int btnAreaH = 24 + pad * 2;   // высота кнопок + отступы
    int footerH  = 14;
    int graphBottom = H - btnAreaH - footerH - pad;

    if (graphBottom > y + 20) {
        graphRect_ = wxRect(pad, y, W - pad * 2, graphBottom - y);
        drawSparkline(dc, graphRect_);
    } else {
        graphRect_ = wxRect();
    }

    // --- Нижняя строка: время и ошибка ---
    int footerY = H - btnAreaH - footerH;
    if (!state_.lastUpdate.empty()) {
        wxDateTime last;
        last.ParseFormat(wxString::FromUTF8(state_.lastUpdate),
                         "%Y-%m-%d %H:%M:%S");
        bool fresh = last.IsValid() &&
                     (wxDateTime::Now() - last).GetSeconds() < 15;

        dc.SetFont(wxFont(7, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_ITALIC,
                          wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(fresh ? wxColour(120, 120, 120) : kRed);
        wxString t = wxString::FromUTF8(state_.lastUpdate);
        if (t.length() >= 19) t = t.Mid(11);
        wxSize tsz = dc.GetTextExtent(t);
        dc.DrawText(t, W - pad - tsz.x, footerY);
    }
    if (!state_.error.empty()) {
        dc.SetFont(wxFont(7, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_ITALIC,
                          wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(kRed);
        wxString e = wxString::FromUTF8(state_.error);
        if (e.length() > 40) e = e.Left(37) + "...";
        dc.DrawText(e, pad, footerY);
    }
}