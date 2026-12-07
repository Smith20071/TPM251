#include "data/SettingsRepository.h"
#include "app/App.h"
#include "ui/TelemetryDialog.h"
#include <wx/dcbuffer.h>
#include <wx/datetime.h>
#include <algorithm>
#include <cmath>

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
        Bind(wxEVT_PAINT, &ChartPanel::onPaint, this);
        Bind(wxEVT_MOUSEWHEEL, &ChartPanel::onWheel, this);
    }

    void setData(const std::vector<TelemetryPoint>* view,
                 const wxDateTime& from, const wxDateTime& to)
    {
        view_ = view;
        from_ = from;
        to_   = to;
        Refresh();
    }

private:
    void onWheel(wxMouseEvent& e) {
        wxMouseEvent copy(e);
        wxPostEvent(GetParent(), copy);
    }

    void onPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxSize sz = GetClientSize();
        int W = sz.x, H = sz.y;
        if (W <= 0 || H <= 0) return;

        dc.SetBackground(wxBrush(*wxWHITE));
        dc.Clear();

        const int padL = 55, padR = 20, padT = 10, padB = 25;
        wxRect plot(padL, padT, W - padL - padR, H - padT - padB);
        if (plot.width <= 10 || plot.height <= 10) return;

        dc.SetPen(wxPen(wxColour(120, 120, 120), 1));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(plot);

        dc.SetPen(wxPen(wxColour(225, 225, 225), 1));
        for (int i = 1; i < 5; ++i) {
            int y = plot.y + plot.height * i / 5;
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

        double mnT = pts[0].temp, mxT = pts[0].temp;
        double mnS = pts[0].setpoint, mxS = pts[0].setpoint;
        for (const auto& p : pts) {
            mnT = std::min(mnT, p.temp);  mxT = std::max(mxT, p.temp);
            if (p.has_setpoint) {
                mnS = std::min(mnS, p.setpoint);
                mxS = std::max(mxS, p.setpoint);
            }
        }
        double mn = std::min(mnT, mnS);
        double mx = std::max(mxT, mxS);
        if (mx - mn < 5.0) { mn -= 10.0; mx += 10.0; }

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

        dc.SetPen(wxPen(wxColour(80, 120, 200), 1));
        wxPoint prevS; bool haveS = false;
        for (const auto& p : pts) {
            if (!p.has_setpoint) continue;
            wxPoint pt(xFor(wxString::FromUTF8(p.created_at)), yFor(p.setpoint));
            if (haveS) dc.DrawLine(prevS, pt);
            prevS = pt; haveS = true;
        }

        dc.SetPen(wxPen(wxColour(200, 60, 60), 2));
        wxPoint prevT; bool haveT = false;
        for (const auto& p : pts) {
            wxPoint pt(xFor(wxString::FromUTF8(p.created_at)), yFor(p.temp));
            if (haveT) dc.DrawLine(prevT, pt);
            prevT = pt; haveT = true;
        }

        dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(wxColour(60, 60, 60));
        for (int i = 0; i <= 5; ++i) {
            double v = mx - (mx - mn) * i / 5.0;
            int y = plot.y + plot.height * i / 5;
            wxString s = wxString::Format("%.0f", v);
            wxSize ts = dc.GetTextExtent(s);
            dc.DrawText(s, plot.x - ts.x - 5, y - ts.y / 2);
        }
        for (int i = 0; i <= 4; ++i) {
            time_t t = tFrom + static_cast<time_t>(span * i / 4.0);
            wxDateTime dt(t);
            wxString s = dt.Format("%H:%M");
            wxSize ts = dc.GetTextExtent(s);
            int x = plot.x + plot.width * i / 4;
            dc.DrawText(s, x - ts.x / 2, plot.y + plot.height + 4);
        }

        dc.SetPen(wxPen(wxColour(200, 60, 60), 2));
        dc.DrawLine(plot.x + 10, plot.y + 10, plot.x + 30, plot.y + 10);
        dc.SetTextForeground(wxColour(60, 60, 60));
        dc.DrawText("Температура", plot.x + 35, plot.y + 4);

        dc.SetPen(wxPen(wxColour(80, 120, 200), 1));
        dc.DrawLine(plot.x + 130, plot.y + 10, plot.x + 150, plot.y + 10);
        dc.DrawText("Уставка", plot.x + 155, plot.y + 4);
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
        Bind(wxEVT_PAINT,      &OverviewPanel::onPaint, this);
        Bind(wxEVT_LEFT_DOWN,  &OverviewPanel::onLeftDown, this);
        Bind(wxEVT_MOTION,     &OverviewPanel::onMotion, this);
        Bind(wxEVT_LEFT_UP,    &OverviewPanel::onLeftUp, this);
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
            return;
        }

        double mn = overview_->front().temp;
        double mx = mn;
        for (const auto& p : *overview_) {
            mn = std::min(mn, p.temp);
            mx = std::max(mx, p.temp);
        }
        if (mx - mn < 1.0) { mn -= 5.0; mx += 5.0; }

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

        if (windowStart_.IsValid() && windowEnd_.IsValid()) {
            int x1 = xForTime(windowStart_, W);
            int x2 = xForTime(windowEnd_, W);
            if (x2 < x1 + 2) x2 = x1 + 2;
            dc.SetPen(wxPen(wxColour(60, 100, 200), 1));
            dc.SetBrush(wxBrush(wxColour(100, 150, 255, 60)));
            dc.DrawRectangle(x1, 2, x2 - x1, H - 4);
        }
    }

    void onLeftDown(wxMouseEvent& e) {
        dragging_ = true;
        CaptureMouse();
        wxSize sz = GetClientSize();
        wxDateTime t = timeForX(e.GetX(), sz.x);
        wxCommandEvent evt(EVT_OVERVIEW_SEEK);
        evt.SetExtraLong(static_cast<long>(t.GetTicks()));
        wxPostEvent(GetParent(), evt);
    }

    void onMotion(wxMouseEvent& e) {
        if (!dragging_ || !e.LeftIsDown()) return;
        wxSize sz = GetClientSize();
        wxDateTime t = timeForX(e.GetX(), sz.x);
        wxCommandEvent evt(EVT_OVERVIEW_SEEK);
        evt.SetExtraLong(static_cast<long>(t.GetTicks()));
        wxPostEvent(GetParent(), evt);
    }

    void onLeftUp(wxMouseEvent&) {
        dragging_ = false;
        if (HasCapture()) ReleaseMouse();
    }

    const std::vector<TelemetryPoint>* overview_ = nullptr;
    wxDateTime fullStart_, fullEnd_, windowStart_, windowEnd_;
    bool dragging_ = false;
};

// ============================================================
//  TelemetryDialog
// ============================================================
TelemetryDialog::TelemetryDialog(wxWindow* parent,
                                 TelemetryRepository& repo,
                                 int deviceId,
                                 const wxString& deviceName)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("Телеметрия: %s (печь %d)", deviceName, deviceId),
               wxDefaultPosition, wxSize(1100, 700),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , deviceId_(deviceId)
    , deviceName_(deviceName)
{
    selectedDate_ = wxDateTime::Today();
    windowEnd_    = wxDateTime::Now();
    autoFollow_   = true;

    // Загружаем сохранённый масштаб
    windowMinutes_ = 10;
    App* app = dynamic_cast<App*>(wxTheApp);
    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg) && cfg.telemetry_scale > 0)
            windowMinutes_ = cfg.telemetry_scale;
    }

    createControls();

    loadDay(selectedDate_);
    rebuildOverview();
    rebuildView();
    updateNavigation();

    timer_ = new wxTimer(this);
    Bind(wxEVT_TIMER, &TelemetryDialog::onTimer, this);
    timer_->Start(2000);

    CentreOnParent();
}

TelemetryDialog::~TelemetryDialog() {
    if (timer_) timer_->Stop();
}

void TelemetryDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxBoxSizer* top = new wxBoxSizer(wxHORIZONTAL);

    top->Add(new wxStaticText(this, wxID_ANY, "Дата:"),
             0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    datePicker_ = new wxDatePickerCtrl(this, wxID_ANY, selectedDate_,
                                       wxDefaultPosition, wxDefaultSize,
                                       wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    top->Add(datePicker_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);

    top->Add(new wxStaticText(this, wxID_ANY, "Масштаб:"),
             0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    scaleChoice_ = new wxChoice(this, wxID_ANY);
    scaleChoice_->Append("1 мин");
    scaleChoice_->Append("5 мин");
    scaleChoice_->Append("10 мин");
    scaleChoice_->Append("30 мин");
    scaleChoice_->Append("1 час");
    scaleChoice_->Append("6 часов");
    scaleChoice_->Append("24 часа");
      // Устанавливаем индекс по сохранённому масштабу
    static const int scaleMinutes[] = { 1, 5, 10, 30, 60, 360, 1440 };
    int savedIdx = 2;
    for (int i = 0; i < 7; ++i) {
        if (scaleMinutes[i] == windowMinutes_) { savedIdx = i; break; }
    }
    scaleChoice_->SetSelection(savedIdx);
    top->Add(scaleChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);

    btnNow_ = new wxButton(this, wxID_ANY, "Сейчас");
    top->Add(btnNow_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);

    top->AddStretchSpacer();

    statusText_ = new wxStaticText(this, wxID_ANY, "");
    top->Add(statusText_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(top, 0, wxEXPAND | wxALL, 8);

    chart_ = new ChartPanel(this);
    v->Add(chart_, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    overviewPanel_ = new OverviewPanel(this);
    v->Add(overviewPanel_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, 8);
    
    v->SetItemMinSize(overviewPanel_, -1, 60);

    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);
    bottom->AddStretchSpacer();
    bottom->Add(new wxButton(this, wxID_CANCEL, "Закрыть"), 0);
    v->Add(bottom, 0, wxEXPAND | wxALL, 8);

    SetSizer(v);
    Layout();

    Bind(wxEVT_CHOICE,       &TelemetryDialog::onScaleChanged, this, scaleChoice_->GetId());
    Bind(wxEVT_DATE_CHANGED, &TelemetryDialog::onDateChanged,  this, datePicker_->GetId());
    Bind(wxEVT_BUTTON,       &TelemetryDialog::onNowClicked,   this, btnNow_->GetId());
    Bind(wxEVT_BUTTON,       &TelemetryDialog::onClose,        this, wxID_CANCEL);
    Bind(wxEVT_MOUSEWHEEL,   &TelemetryDialog::onMouseWheel,   this);
    Bind(EVT_OVERVIEW_SEEK,  &TelemetryDialog::onOverviewClick, this);
}

void TelemetryDialog::loadDay(const wxDateTime& date) {
    wxDateTime from = date;
    wxDateTime to;
    if (isCurrentDay()) {
        to = wxDateTime::Now();
    } else {
        to = wxDateTime(date).Add(wxDateSpan::Day());
        to -= wxTimeSpan::Seconds(1);
    }

    data_.clear();
    if (!repo_.loadRange(deviceId_, toIso(from), toIso(to), 500000, data_)) {
        wxMessageBox("Не удалось загрузить телеметрию:\n"
                     + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
    }

    if (!data_.empty()) {
        lastLoadedTime_ = parseIso(data_.back().created_at);
    } else {
        lastLoadedTime_ = from;
    }
}

void TelemetryDialog::loadIncremental() {
    if (!isCurrentDay()) return;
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
}

void TelemetryDialog::rebuildView() {
    view_.clear();

    if (data_.empty()) {
        if (chart_) chart_->setData(&view_, windowEnd_, windowEnd_);
        return;
    }

    std::sort(data_.begin(), data_.end(),
              [](const TelemetryPoint& a, const TelemetryPoint& b) {
                  return a.created_at < b.created_at;
              });

    wxDateTime from = windowEnd_ - wxTimeSpan::Minutes(windowMinutes_);
    wxDateTime to   = windowEnd_;

    std::vector<TelemetryPoint> filtered;
    filtered.reserve(1500);
    for (const auto& p : data_) {
        wxDateTime t = parseIso(p.created_at);
        if (t.IsValid() && t >= from && t <= to) {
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
        double sumT = 0, sumS = 0, sumO = 0;
        int cnt = 0;
        wxDateTime bucketStart = parseIso(filtered[0].created_at);

        auto flush = [&]() {
            if (cnt == 0) return;
            TelemetryPoint p;
            p.device_id  = deviceId_;
            p.created_at = toIso(bucketStart);
            p.temp       = sumT / cnt;
            p.setpoint   = sumS / cnt;
            p.output     = static_cast<int>(sumO / cnt);
            p.has_setpoint = true;
            p.has_output   = true;
            view_.push_back(std::move(p));
            sumT = sumS = sumO = 0;
            cnt = 0;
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
            sumS += p.setpoint;
            sumO += p.output;
            ++cnt;
        }
        flush();
    }

    if (chart_) chart_->setData(&view_, from, to);
}

void TelemetryDialog::rebuildOverview() {
    overview_.clear();
    if (data_.empty()) {
        if (overviewPanel_) {
            overviewPanel_->setData(nullptr, windowEnd_, windowEnd_,
                                    windowEnd_, windowEnd_);
        }
        return;
    }

    std::sort(data_.begin(), data_.end(),
              [](const TelemetryPoint& a, const TelemetryPoint& b) {
                  return a.created_at < b.created_at;
              });

    // Ищем валидные границы (игнорируем битые записи с пустым временем)
    wxDateTime fullStart, fullEnd;
    for (const auto& p : data_) {
        wxDateTime t = parseIso(p.created_at);
        if (t.IsValid()) {
            if (!fullStart.IsValid()) fullStart = t;
            fullEnd = t;
        }
    }

    if (!fullStart.IsValid()) {
        if (overviewPanel_) {
            overviewPanel_->setData(nullptr, windowEnd_, windowEnd_,
                                    windowEnd_, windowEnd_);
        }
        return;
    }

    if (fullEnd <= fullStart) {
        for (const auto& p : data_) {
            if (parseIso(p.created_at).IsValid()) overview_.push_back(p);
        }
        if (overviewPanel_) {
            overviewPanel_->setData(&overview_, fullStart, fullEnd,
                                    windowEnd_ - wxTimeSpan::Minutes(windowMinutes_),
                                    windowEnd_);
        }
        return;
    }

    long totalSec = (fullEnd - fullStart).GetSeconds().ToLong();
    long bucketSec = totalSec / 1000;
    if (bucketSec < 1) bucketSec = 1;

    auto bucketKey = [&](const wxDateTime& t) -> long {
        return static_cast<long>(t.GetTicks() / bucketSec);
    };

    long curKey = -1;
    double sumT = 0;
    int cnt = 0;
    wxDateTime bucketStart;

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
        overview_.push_back(std::move(p));
        sumT = 0; cnt = 0;
    };

    for (const auto& p : data_) {
        wxDateTime t = parseIso(p.created_at);
        if (!t.IsValid()) continue; // Пропускаем битые точки

        long key = bucketKey(t);
        if (curKey == -1) {
            curKey = key;
            bucketStart = t;
        } else if (key != curKey) {
            flush();
            curKey = key;
            bucketStart = t;
        }
        sumT += p.temp;
        ++cnt;
    }
    flush();

    if (overviewPanel_) {
        overviewPanel_->setData(&overview_, fullStart, fullEnd,
                                windowEnd_ - wxTimeSpan::Minutes(windowMinutes_),
                                windowEnd_);
    }
}

void TelemetryDialog::setWindowEnd(const wxDateTime& t, bool userAction) {
    windowEnd_ = t;

    if (!data_.empty()) {
        wxDateTime first = parseIso(data_.front().created_at);
        wxDateTime last  = parseIso(data_.back().created_at);
        
        if (first.IsValid() && windowEnd_ < first + wxTimeSpan::Minutes(windowMinutes_ / 2))
            windowEnd_ = first + wxTimeSpan::Minutes(windowMinutes_ / 2);
            
        if (isCurrentDay()) {
            if (windowEnd_ > wxDateTime::Now()) windowEnd_ = wxDateTime::Now();
        } else {
            if (last.IsValid() && windowEnd_ > last + wxTimeSpan::Minutes(windowMinutes_ / 2))
                windowEnd_ = last + wxTimeSpan::Minutes(windowMinutes_ / 2);
        }
    }

    if (userAction) autoFollow_ = false;

    rebuildView();
    if (!data_.empty()) {
        wxDateTime fullStart, fullEnd;
        for (const auto& p : data_) {
            wxDateTime t = parseIso(p.created_at);
            if (t.IsValid()) {
                if (!fullStart.IsValid()) fullStart = t;
                fullEnd = t;
            }
        }
        
        if (fullStart.IsValid()) {
            overviewPanel_->setData(&overview_, fullStart, fullEnd,
                                    windowEnd_ - wxTimeSpan::Minutes(windowMinutes_),
                                    windowEnd_);
        }
    }
    updateNavigation();
}

void TelemetryDialog::updateNavigation() {
    if (!statusText_) return;

    wxDateTime from = windowEnd_ - wxTimeSpan::Minutes(windowMinutes_);
    wxString s = wxString::Format(
        "Точек: %d   %s – %s   %s",
        static_cast<int>(view_.size()),
        from.Format("%d.%m %H:%M"),
        windowEnd_.Format("%d.%m %H:%M"),
        autoFollow_ ? "[слежение]" : "");
    statusText_->SetLabel(s);
}

bool TelemetryDialog::isCurrentDay() const {
    wxDateTime today = wxDateTime::Today();
    return selectedDate_.IsSameDate(today);
}

void TelemetryDialog::onScaleChanged(wxCommandEvent&) {
    static const int scaleMinutes[] = { 1, 5, 10, 30, 60, 360, 1440 };
    int sel = scaleChoice_->GetSelection();
    if (sel < 0) sel = 2;
    windowMinutes_ = scaleMinutes[sel];

    // Сохраняем масштаб для следующего открытия
    App* app = dynamic_cast<App*>(wxTheApp);
    if (app) {
        SettingsRepository sr(app->db());
        AppSettings cfg;
        if (sr.load(cfg)) {
            cfg.telemetry_scale = windowMinutes_;
            sr.save(cfg);
        }
    }

    if (autoFollow_) {
        windowEnd_ = isCurrentDay() ? wxDateTime::Now()
                                    : selectedDate_ + wxTimeSpan::Hours(23) + wxTimeSpan::Minutes(59);
    }
    rebuildView();
    if (!data_.empty()) {
        wxDateTime fullStart, fullEnd;
        for (const auto& p : data_) {
            wxDateTime t = parseIso(p.created_at);
            if (t.IsValid()) {
                if (!fullStart.IsValid()) fullStart = t;
                fullEnd = t;
            }
        }
        
        if (fullStart.IsValid()) {
            overviewPanel_->setData(&overview_, fullStart, fullEnd,
                                    windowEnd_ - wxTimeSpan::Minutes(windowMinutes_),
                                    windowEnd_);
        }
    }
    updateNavigation();
}

void TelemetryDialog::onDateChanged(wxDateEvent&) {
    wxDateTime newDate = datePicker_->GetValue();
    wxDateTime newDay = newDate;
    newDay.ResetTime();

    if (newDay.IsSameDate(selectedDate_)) return;

    int r = wxMessageBox(
        wxString::Format("Загрузить телеметрию за %s?",
                         newDay.Format("%d.%m.%Y")),
        "Загрузка данных",
        wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (r != wxYES) {
        datePicker_->SetValue(selectedDate_);
        return;
    }

    selectedDate_ = newDay;

    if (isCurrentDay()) {
        windowEnd_  = wxDateTime::Now();
        autoFollow_ = true;
    } else {
        windowEnd_  = selectedDate_ + wxTimeSpan::Hours(23) + wxTimeSpan::Minutes(59);
        autoFollow_ = false;
    }

    loadDay(selectedDate_);
    rebuildOverview();
    rebuildView();
    updateNavigation();
}

void TelemetryDialog::onNowClicked(wxCommandEvent&) {
    selectedDate_ = wxDateTime::Today();
    datePicker_->SetValue(selectedDate_);
    windowEnd_  = wxDateTime::Now();
    autoFollow_ = true;

    loadDay(selectedDate_);
    rebuildOverview();
    rebuildView();
    updateNavigation();
}

void TelemetryDialog::onTimer(wxTimerEvent&) {
    if (!isCurrentDay()) return;

    loadIncremental();
    rebuildOverview();

    if (autoFollow_) {
        windowEnd_ = wxDateTime::Now();
        rebuildView();
        if (!data_.empty()) {
            wxDateTime fullStart, fullEnd;
            for (const auto& p : data_) {
                wxDateTime t = parseIso(p.created_at);
                if (t.IsValid()) {
                    if (!fullStart.IsValid()) fullStart = t;
                    fullEnd = t;
                }
            }
            
            if (fullStart.IsValid()) {
                overviewPanel_->setData(&overview_, fullStart, fullEnd,
                                        windowEnd_ - wxTimeSpan::Minutes(windowMinutes_),
                                        windowEnd_);
            }
        }
        updateNavigation();
    }
}

void TelemetryDialog::onMouseWheel(wxMouseEvent& e) {
    int delta = e.GetWheelRotation();
    if (delta == 0) return;

    long stepMin = windowMinutes_ / 10;
    if (stepMin < 1) stepMin = 1;

    wxTimeSpan span = wxTimeSpan::Minutes(delta > 0 ? stepMin : -stepMin);
    setWindowEnd(windowEnd_ + span, true);
}

void TelemetryDialog::onOverviewClick(wxCommandEvent& e) {
    time_t t = static_cast<time_t>(e.GetExtraLong());
    wxDateTime center(t);
    wxDateTime newEnd = center + wxTimeSpan::Minutes(windowMinutes_ / 2);
    setWindowEnd(newEnd, true);
}

void TelemetryDialog::onClose(wxCommandEvent&) {
    if (timer_) timer_->Stop();
    EndModal(wxID_OK);
}