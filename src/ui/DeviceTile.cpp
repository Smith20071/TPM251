#include "ui/DeviceTile.h"
#include <wx/dcbuffer.h>
#include <wx/datetime.h>
#include <wx/tokenzr.h>
#include <algorithm>

wxDEFINE_EVENT(EVT_TILE_TELEMETRY_CLICKED, wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_START_CLICKED,     wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_START_FROM_STEP_CLICKED, wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_STEP_EDIT_REQUESTED, wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_STOP_CLICKED,      wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_SERVICE_CHANGED,   wxCommandEvent);
wxDEFINE_EVENT(EVT_TILE_WARMUP_CLICKED,    wxCommandEvent);

namespace {

const wxColour kGreen ( 50, 180,  50);
const wxColour kYellow(230, 180,  30);
const wxColour kGray  (160, 160, 160);
const wxColour kRed   (200,  50,  50);
const wxColour kBlue  ( 80,  80, 200);
const wxColour kTesting(190, 90,   0);

// Ось температуры на плитке фиксированная: 0..1300 °C
const double kGraphTempMin = 0.0;
const double kGraphTempMax = 1300.0;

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

// Цвет по температуре: холодная — синяя, 50 °C — зелёная,
// 300 °C — оранжевая, 800 °C и выше — красная.
wxColour tempColour(double t) {
    struct Stop { double t; int r, g, b; };
    static const Stop stops[] = {
        {  30.0,  60, 110, 220 },
        {  50.0,  30, 150,  60 },
        { 300.0, 235, 150,   0 },
        { 800.0, 200,  20,  20 },
    };
    const int n = sizeof(stops) / sizeof(stops[0]);

    if (t <= stops[0].t)
        return wxColour(stops[0].r, stops[0].g, stops[0].b);
    if (t >= stops[n - 1].t)
        return wxColour(stops[n - 1].r, stops[n - 1].g, stops[n - 1].b);

    for (int i = 1; i < n; ++i) {
        if (t > stops[i].t) continue;
        const Stop& a = stops[i - 1];
        const Stop& b = stops[i];
        const double k = (t - a.t) / (b.t - a.t);
        return wxColour(
            static_cast<unsigned char>(a.r + (b.r - a.r) * k),
            static_cast<unsigned char>(a.g + (b.g - a.g) * k),
            static_cast<unsigned char>(a.b + (b.b - a.b) * k));
    }
    return wxColour(200, 20, 20);
}

constexpr int kBtnH     = 22;
constexpr int kBtnGap   = 4;
constexpr int kBtnPad   = 6;

// Высота нижней панели: полоса «выключатель + время» и два ряда кнопок
constexpr int kBandH    = 28;
constexpr int kButtonsH = kBandH + kBtnH * 2 + kBtnGap * 2 + kBtnPad;

// Размеры выключателя обслуживания
constexpr int kSwitchW = 34;
constexpr int kSwitchH = 16;

// Переноска по словам: wxDC::DrawLabel на узкой плитке обрезает длинную
// строку вместо переноса. Рисуем сами и не заходим ниже maxY.
int drawWrappedText(wxDC& dc, const wxString& text,
                    int x, int y, int w, int lineH, int maxY) {
    const wxArrayString paras = wxSplit(text, '\n');
    int yy = y;

    for (const auto& para : paras) {
        if (para.IsEmpty()) { yy += lineH / 2; continue; }

        wxString line;
        wxStringTokenizer tk(para, " ");
        while (tk.HasMoreTokens()) {
            const wxString word = tk.GetNextToken();
            const wxString probe = line.IsEmpty() ? word : line + " " + word;

            if (!line.IsEmpty() && dc.GetTextExtent(probe).x > w) {
                if (yy + lineH > maxY) return yy - y;
                dc.DrawText(line, x, yy);
                yy += lineH;
                line = word;
            } else {
                line = probe;
            }
        }
        if (!line.IsEmpty()) {
            if (yy + lineH > maxY) return yy - y;
            dc.DrawText(line, x, yy);
            yy += lineH;
        }
    }
    return yy - y;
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
    // Плитка должна помещаться и при восьми печах: ниже нижняя панель
    // (полоса «выключатель + время» и два ряда кнопок) занимает 76 px,
    // плюс таблица шагов из трёх строк с крупной уставкой.
    SetMinSize(wxSize(220, 370));

    wxFont f = GetFont();
    f.SetPointSize(8);

    for (int k = 0; k < 3; ++k) {
        btnStart_[k] = new wxButton(this, wxID_ANY,
                                    wxString::Format("Старт %d", k + 1));
        btnStart_[k]->SetFont(f);
        btnStart_[k]->Enable(false);
        btnStart_[k]->SetToolTip(
            wxString::Format("Запустить программу %d, загруженную в прибор. "
                             "Кнопка активна, только если в этом слоте есть шаги.", k + 1));
        const int slot = k + 1;
        btnStart_[k]->Bind(wxEVT_BUTTON, [this, slot](wxCommandEvent&) {
            postStart(slot);
        });
    }

    btnStop_ = new wxButton(this, wxID_ANY, "Стоп");
    btnStop_->SetFont(f);
    btnStop_->Enable(false);
    btnStop_->SetToolTip("Остановить выполнение программы.");

    Bind(wxEVT_PAINT,     &DeviceTile::onPaint, this);
    Bind(wxEVT_LEFT_DOWN, &DeviceTile::onLeftDown, this);
    Bind(wxEVT_MOTION,    &DeviceTile::onMouseMove, this);
    Bind(wxEVT_LEAVE_WINDOW, &DeviceTile::onMouseLeave, this);
    Bind(wxEVT_CONTEXT_MENU, &DeviceTile::onContextMenu, this);
    Bind(wxEVT_SIZE,      &DeviceTile::onSize, this);
    blinkTimer_.SetOwner(this);
    Bind(wxEVT_TIMER,     &DeviceTile::onBlinkTimer, this);
    btnStop_->Bind(wxEVT_BUTTON, &DeviceTile::onStopBtn, this);

    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 5; ++i)
            stepRects_[k][i] = wxRect();

    layoutButtons();
}

// ============================================================
//  Внешние сеттеры
// ============================================================
void DeviceTile::setState(const DeviceState& state) {
    if (!service_) return;   // печь не обслуживается - данные не принимаем

    state_ = state;
    if (!startFromStepAllowed() ||
        (hoverStepSlot_ != 0 &&
         !stepConfigured(hoverStepSlot_, hoverStepNumber_)))
        clearStepHover();

    // Добавляем точку в историю, если есть время и связь
    if (state.connected && !state.lastUpdate.empty()) {
        wxDateTime t;
        t.ParseFormat(wxString::FromUTF8(state.lastUpdate), "%Y-%m-%d %H:%M:%S");
        if (t.IsValid()) {
            bool add = history_.empty();
            if (!add) {
                const auto& back = history_.back();
                add = (back.second != state.temperature) ||
                      ((t - back.first).GetSeconds() >= 1);
            }
            if (add) history_.push_back(std::make_pair(t, state.temperature));
        }
    }

    if (!history_.empty()) {
        wxDateTime cutoff = wxDateTime::Now() - wxTimeSpan::Minutes(kHistoryMinutes);
        while (!history_.empty() && history_.front().first < cutoff)
            history_.pop_front();
    }

    // Кнопки: запускать можно только программу, которая есть в приборе,
    // и когда прибор стоит (0) или только что завершил программу (3).
    const bool readyToStart = state_.connected &&
                              (state_.mode == 0 || state_.mode == 3);
    for (int k = 0; k < 3; ++k)
        btnStart_[k]->Enable(readyToStart && state_.slotLoaded(k + 1));
    btnStop_->Enable(state_.connected && state_.mode != 0);

    Refresh();
}

void DeviceTile::setDeviceName(const wxString& name) {
    deviceName_ = name;
    Refresh();
}

void DeviceTile::preloadHistory(
        const std::vector<std::pair<wxDateTime, double>>& points) {
    history_.clear();

    for (const auto& p : points)
        if (p.first.IsValid())
            history_.push_back(p);

    std::sort(history_.begin(), history_.end(),
              [](const std::pair<wxDateTime, double>& a,
                 const std::pair<wxDateTime, double>& b) {
                  return a.first < b.first;
              });

    // Оставляем только окно графика
    const wxDateTime cutoff =
        wxDateTime::Now() - wxTimeSpan::Minutes(kHistoryMinutes);
    while (!history_.empty() && history_.front().first < cutoff)
        history_.pop_front();

    Refresh();
}

void DeviceTile::setLinkRecovery(bool active, bool expired, int totalSec,
                                 const wxDateTime& since) {
    linkActive_   = active;
    linkExpired_  = expired;
    linkTotalSec_ = totalSec > 0 ? totalSec : 0;
    linkSince_    = since;

    if (active && !expired) {
        blinkOn_ = true;
        if (!blinkTimer_.IsRunning()) blinkTimer_.Start(250);
    } else {
        blinkTimer_.Stop();
        blinkOn_ = true;
    }
    Refresh();
}

void DeviceTile::setWarmupState(int state, const wxString& tip) {
    if (warmupState_ == state && warmupTip_ == tip) return;
    warmupState_ = state;
    warmupTip_ = tip;
    Refresh();
}

void DeviceTile::onBlinkTimer(wxTimerEvent&) {
    blinkOn_ = !blinkOn_;   // мигание надписи «Соединение...»
    Refresh();
}

void DeviceTile::setService(bool on) {
    if (service_ == on) return;
    service_ = on;

    if (!on) {
        // Старые показания не оставляем: печь не опрашивается
        state_ = DeviceState();
        state_.id = deviceId_;
        state_.connected = false;
        history_.clear();
        for (int k = 0; k < 3; ++k) btnStart_[k]->Enable(false);
        btnStop_->Enable(false);
        clearStepHover();
        setLinkRecovery(false, false, 0, wxDateTime());
    }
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
    const wxSize sz = GetClientSize();
    const int W = sz.x, H = sz.y;
    if (W <= 0 || H <= 0) return;

    const int btnW = (W - kBtnPad * 2 - kBtnGap * 2) / 3;
    const int yStop  = H - kBtnPad - kBtnH;
    const int yStart = yStop - kBtnGap - kBtnH;

    for (int k = 0; k < 3; ++k)
        btnStart_[k]->SetSize(kBtnPad + k * (btnW + kBtnGap), yStart, btnW, kBtnH);
    btnStop_->SetSize(kBtnPad, yStop, W - kBtnPad * 2, kBtnH);
}

// ============================================================
//  Обработчики
// ============================================================
void DeviceTile::onLeftDown(wxMouseEvent& e) {
    // Клик по иконке-часикам планировщика «Прогрев печи».
    if (!warmupIconRect_.IsEmpty() && warmupIconRect_.Contains(e.GetPosition())) {
        wxCommandEvent evt(EVT_TILE_WARMUP_CLICKED);
        evt.SetInt(deviceId_);
        evt.SetEventObject(this);
        wxPostEvent(GetParent(), evt);
        return;
    }

    // Клик по выключателю обслуживания
    const wxRect sw = switchRect();
    if (!sw.IsEmpty() && sw.Contains(e.GetPosition())) {
        wxCommandEvent evt(EVT_TILE_SERVICE_CHANGED);
        evt.SetInt(deviceId_);
        evt.SetExtraLong(service_ ? 0 : 1);
        evt.SetEventObject(this);
        wxPostEvent(GetParent(), evt);
        return;
    }

    if (graphRect_.Contains(e.GetPosition())) {
        wxCommandEvent evt(EVT_TILE_TELEMETRY_CLICKED);
        evt.SetInt(deviceId_);
        evt.SetEventObject(this);
        wxPostEvent(GetParent(), evt);
    }
    e.Skip();
}

void DeviceTile::onMouseMove(wxMouseEvent& e) {
    const wxRect sw = switchRect();
    const bool overSwitch = !sw.IsEmpty() && sw.Contains(e.GetPosition());
    if (overSwitch != mouseOverSwitch_) {
        mouseOverSwitch_ = overSwitch;
        Refresh();   // подсветить выключатель под курсором
    }

    const bool overWarmup = !warmupIconRect_.IsEmpty() &&
                            warmupIconRect_.Contains(e.GetPosition());

    int slot = 0, step = 0;
    const bool overStep = startFromStepAllowed() &&
                          stepCellAt(e.GetPosition(), slot, step) &&
                          stepConfigured(slot, step);
    const bool hoverChanged = overStep
        ? (hoverStepSlot_ != slot || hoverStepNumber_ != step)
        : (hoverStepSlot_ != 0);
    if (hoverChanged) {
        hoverStepSlot_ = overStep ? slot : 0;
        hoverStepNumber_ = overStep ? step : 0;
        Refresh();
    }

    // Ненавязчивая подсказка: рука и короткий tooltip только над шагом,
    // с которого сейчас действительно можно запустить программу.
    if (overWarmup) {
        if (stepToolTip_ != warmupTip_) {
            SetToolTip(warmupTip_);
            stepToolTip_ = warmupTip_;
        }
    } else if (overStep) {
        const wxString tip = wxString::Format("ПКМ — запуск или изменение шага %d", step);
        if (stepToolTip_ != tip) {
            SetToolTip(tip);
            stepToolTip_ = tip;
        }
    } else if (!stepToolTip_.empty()) {
        UnsetToolTip();
        stepToolTip_.clear();
    }

    SetCursor((overSwitch || overStep || overWarmup) ? wxCursor(wxCURSOR_HAND)
                                                    : wxCursor(wxCURSOR_ARROW));
    e.Skip();
}

void DeviceTile::onMouseLeave(wxMouseEvent& e) {
    if (mouseOverSwitch_) {
        mouseOverSwitch_ = false;
        Refresh();
    }
    clearStepHover();
    SetCursor(wxCursor(wxCURSOR_ARROW));
    e.Skip();
}

void DeviceTile::onContextMenu(wxContextMenuEvent& e) {
    wxPoint screenPos = e.GetPosition();
    if (screenPos == wxDefaultPosition) screenPos = wxGetMousePosition();
    const wxPoint pos = ScreenToClient(screenPos);
    int slot = 0, step = 0;
    if (!service_ || !state_.connected || !stepCellAt(pos, slot, step)) {
        e.Skip();
        return;
    }
    const bool configured = stepConfigured(slot, step);
    const bool canEdit = state_.mode == 0;
    wxMenu menu;
    std::vector<std::pair<int,int>> actions; // id -> op (0=start, 1=edit, 2=delete, 3=insert, 4=add)
    auto addItem = [&](const wxString& label, int op) {
        const int id = wxWindow::NewControlId();
        menu.Append(id, label);
        actions.push_back({id, op});
    };
    if (configured && startFromStepAllowed())
        addItem(wxString::Format("Запустить с шага %d", step), 0);
    if (canEdit) {
        if (configured) {
            addItem(wxString::Format("Изменить шаг %d…", step), 1);
            addItem(wxString::Format("Добавить шаг перед %d…", step), 3);
            addItem(wxString::Format("Удалить шаг %d", step), 2);
        } else {
            addItem(wxString::Format("Добавить шаг %d…", step), 4);
        }
    }
    if (menu.GetMenuItemCount() == 0) { e.Skip(); return; }
    int chosen = -1;
    for (const auto& a : actions)
        menu.Bind(wxEVT_MENU, [&chosen](wxCommandEvent& ev) { chosen = ev.GetId(); }, a.first);
    PopupMenu(&menu, pos);
    for (const auto& a : actions) {
        if (a.first != chosen) continue;
        if (a.second == 0) postStartFromStep(slot, step);
        else postStepEdit(a.second, slot, step);
        return;
    }
}

bool DeviceTile::startFromStepAllowed() const {
    return service_ && state_.connected &&
           (state_.mode == 0 || state_.mode == 3);
}

bool DeviceTile::stepConfigured(int slot, int step) const {
    if (slot < 1 || slot > 3 || step < 1 || step > 5) return false;
    for (const auto& s : state_.slotSteps[slot - 1])
        if (s.number == step) return s.temp > 0;
    return false;
}

bool DeviceTile::stepCellAt(const wxPoint& pos, int& slot, int& step) const {
    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i < 5; ++i) {
            if (!stepRects_[k][i].IsEmpty() &&
                stepRects_[k][i].Contains(pos)) {
                slot = k + 1;
                step = i + 1;
                return true;
            }
        }
    }
    return false;
}

void DeviceTile::clearStepHover() {
    const bool hadHover = hoverStepSlot_ != 0;
    hoverStepSlot_ = 0;
    hoverStepNumber_ = 0;
    if (!stepToolTip_.empty()) {
        UnsetToolTip();
        stepToolTip_.clear();
    }
    if (hadHover) Refresh();
}

// Прямоугольник выключателя: нижняя строка панели, слева
wxRect DeviceTile::switchRect() const {
    const wxSize sz = GetClientSize();
    const int W = sz.x, H = sz.y;
    if (W <= 0 || H <= 0) return wxRect();

    const int yStop  = H - kBtnPad - kBtnH;
    const int yStart = yStop - kBtnGap - kBtnH;
    const int yBand  = yStart - kBtnGap - kBandH;
    return wxRect(kBtnPad, yBand + (kBandH - kSwitchH) / 2, kSwitchW, kSwitchH);
}

// Выключатель обслуживания: дорожка, кружок и подпись «Включена/Отключена».
// Рисуется в обоих состояниях — это единственный способ включить печь обратно.
// Возвращает x сразу после подписи: на этой же полосе справа идёт время.
int DeviceTile::drawServiceSwitch(wxDC& dc) {
    const wxRect r = switchRect();
    if (r.IsEmpty() || r.width <= 4) return kBtnPad;

    const int radius = r.height / 2;
    const bool hovered = mouseOverSwitch_;

    // Дорожка: зелёная включено, серая выключено
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(service_ ? (hovered ? wxColour(40, 160, 40) : kGreen)
                                 : (hovered ? wxColour(190, 190, 190)
                                            : wxColour(205, 205, 205))));
    dc.DrawRoundedRectangle(r, radius);

    // Кружок: справа — включено, слева — выключено
    const int d = r.height - 4;
    const int cx = service_ ? r.x + r.width - d / 2 - 2 : r.x + d / 2 + 2;
    const int cy = r.y + r.height / 2;
    dc.SetPen(wxPen(service_ ? wxColour(30, 120, 30) : wxColour(165, 165, 165)));
    dc.SetBrush(*wxWHITE_BRUSH);
    dc.DrawCircle(wxPoint(cx, cy), d / 2);

    // Подпись справа от выключателя — состояние, а не действие
    const wxString label = service_ ? "Включена" : "Отключена";
    dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_NORMAL));
    dc.SetTextForeground(service_ ? wxColour(60, 60, 60)
                                  : wxColour(145, 145, 145));
    const wxSize ls = dc.GetTextExtent(label);
    const int labelX = r.x + r.width + 6;
    dc.DrawText(label, labelX, r.y + (r.height - ls.y) / 2);

    return labelX + ls.x + 8;
}

void DeviceTile::postStart(int slot) {
    wxCommandEvent evt(EVT_TILE_START_CLICKED);
    evt.SetInt(deviceId_);
    evt.SetExtraLong(slot);
    evt.SetEventObject(this);
    wxPostEvent(GetParent(), evt);
}

void DeviceTile::postStartFromStep(int slot, int step) {
    wxCommandEvent evt(EVT_TILE_START_FROM_STEP_CLICKED);
    evt.SetInt(deviceId_);
    evt.SetExtraLong(slot * 10 + step);
    evt.SetEventObject(this);
    wxPostEvent(GetParent(), evt);
}

void DeviceTile::postStepEdit(int op, int slot, int step) {
    wxCommandEvent evt(EVT_TILE_STEP_EDIT_REQUESTED);
    evt.SetInt(deviceId_);
    evt.SetExtraLong(op * 100 + slot * 10 + step);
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

    const bool fresh = last.IsValid() &&
                       (wxDateTime::Now() - last).GetSeconds() < 15;

    wxColour c;
    if (!state_.connected)
        c = (linkActive_ && !linkExpired_) ? kYellow : kGray;
    else if (fresh) c = kGreen;
    else            c = kYellow;

    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(c));
    dc.DrawCircle(x, y, r);
}

// Программы и шаги прибора — таблицей, как на панели ТРМ251:
//
//   ПРГ  Ш1      Ш2     Ш3     Ш4   Ш5
//   1    860     840    600     -    -
//        30/40   5/25   20/30
//
// В клетке уставка крупно, ниже — время нагрева и выдержки помельче.
// Пустой шаг — серая клетка, текущий — зелёная, выбранная программа — рамка.
int DeviceTile::drawPrograms(wxDC& dc, int x, int y, int w) {
    const int y0 = y;

    // На широкой плитке (1x1) таблица не растягивается на всю ширину:
    // клетки по 100+ px смотрятся нелепо. Прижата к левому краю, как и
    // остальные строки плитки.
    if (w > 620) {
        w = 620;
    }

    const int labelW = 22;
    const int cellsW = w - labelW;
    const int cellW  = cellsW / 5;

    // Высота строки — по фактическим размерам шрифтов: при масштабе экрана
    // 125-150 % фиксированные 34 px не хватало, уставка и времена
    // накладывались друг на друга
    dc.SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    const int tempH = dc.GetTextExtent("1000").y;

    dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_NORMAL));
    const int smallH  = dc.GetTextExtent("60/60").y;
    const int headerH = smallH + 4;
    const int rowH    = tempH + smallH + 9;
    // Между строками программ нужен просвет: иначе рамка выбранной
    // (зелёной/синей) строки визуально сливается с соседней строкой.
    const int rowGap  = 6;
    const int rowPitch = rowH + rowGap;

    // Заголовок таблицы
    dc.SetTextForeground(wxColour(125, 125, 125));
    auto centerHeader = [&](const wxString& t, int left, int width) {
        const wxSize ts = dc.GetTextExtent(t);
        dc.DrawText(t, left + (width - ts.x) / 2, y);
    };
    centerHeader("ПРГ", x, labelW);
    for (int i = 0; i < 5; ++i)
        centerHeader(wxString::Format("Ш%d", i + 1),
                     x + labelW + i * cellW, cellW);
    y += headerH;

    for (int k = 0; k < 3; ++k) {
        const int yy = y + k * rowPitch;
        const auto& steps = state_.slotSteps[k];
        const bool loaded   = state_.connected && state_.slotLoaded(k + 1);
        const bool selected = state_.connected && state_.program == k + 1;
        const bool running  = selected && state_.mode == 1;
        const bool finished = selected && state_.mode == 3;

        // Завершённая программа — светлый синий фон по всей строке
        if (finished) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(wxColour(233, 239, 252)));
            dc.DrawRoundedRectangle(x - 2, yy, w + 4, rowH - 2, 4);
        }

        // Номер программы
        dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        dc.SetTextForeground(loaded ? wxColour(40, 40, 40) : wxColour(165, 165, 165));
        dc.DrawText(wxString::Format("%d", k + 1), x + 5, yy + (rowH - 12) / 2);

        // Клетки шагов
        for (int i = 0; i < 5; ++i) {
            const int bx = x + labelW + i * cellW;
            const int bw = cellW - 2;
            const int by = yy + 1;
            const int bh = rowH - 3;
            stepRects_[k][i] = wxRect(bx, by, bw, bh);

            int temp = 0, rate = 0, hold = 0;
            for (const auto& s : steps)
                if (s.number == i + 1) {
                    temp = s.temp; rate = s.rate_min; hold = s.hold_min;
                    break;
                }

            const bool cur = running && temp > 0 && state_.step == i + 1;
            const bool hovered = hoverStepSlot_ == k + 1 &&
                                 hoverStepNumber_ == i + 1 &&
                                 temp > 0 && startFromStepAllowed();

            wxColour fill   = wxColour(236, 236, 236);
            wxColour border = wxColour(214, 214, 214);
            wxColour textCol = wxColour(190, 190, 190);

            if (temp > 0) {
                fill    = *wxWHITE;
                border  = wxColour(190, 190, 190);
                textCol = wxColour(40, 40, 40);
            }
            if (cur) {
                fill    = kGreen;
                border  = kGreen;
                textCol = *wxWHITE;
            }
            if (hovered) {
                fill    = wxColour(232, 241, 255);
                border  = wxColour(70, 130, 200);
                textCol = wxColour(35, 75, 130);
            }

            dc.SetPen(wxPen(border));
            dc.SetBrush(wxBrush(fill));
            dc.DrawRoundedRectangle(bx, by, bw, bh, 3);

            if (temp > 0) {
                // Уставка — крупно, как «Мощность 64 %»
                dc.SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                                  wxFONTWEIGHT_BOLD));
                const wxString t1 = wxString::Format("%d", temp);
                const wxSize s1 = dc.GetTextExtent(t1);
                dc.SetTextForeground(textCol);
                dc.DrawText(t1, bx + (bw - s1.x) / 2, by + 2);

                // Нагрев и выдержка — мельче
                dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                                  wxFONTWEIGHT_NORMAL));
                const wxString t2 = wxString::Format("%d/%d", rate, hold);
                const wxSize s2 = dc.GetTextExtent(t2);
                dc.SetTextForeground(cur ? *wxWHITE : wxColour(105, 105, 105));
                dc.DrawText(t2, bx + (bw - s2.x) / 2, by + bh - smallH - 2);
            }
        }

        // Рамку выбранной программы рисуем ПОСЛЕ ячеек шагов. Иначе нижняя
        // часть рамки совпадает с нижним краем ячеек, и они перекрывают её
        // заливкой — у работающей (зелёной) строки пропадало обрамление снизу.
        // Цвет: выполняется — зелёный, завершена — синий, выбрана — серый.
        if (selected) {
            const wxColour frame = running  ? kGreen
                                  : finished ? kBlue
                                             : wxColour(150, 150, 150);
            dc.SetPen(wxPen(frame, (running || finished) ? 2 : 1));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.DrawRoundedRectangle(x - 2, yy, w + 4, rowH - 2, 4);
        }
    }
    y += 3 * rowH + 2 * rowGap;

    return y - y0;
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

    // Ось температуры фиксированная: 0..1300 °C (без подгонки под данные)
    const double mn = kGraphTempMin;
    const double mx = kGraphTempMax;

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

    dc.SetFont(wxFont(6, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_NORMAL));
    dc.SetTextForeground(wxColour(150, 150, 150));
    dc.DrawText(wxString::Format("%.0f", mx), rect.x + 2, rect.y + 1);
    dc.DrawText(wxString::Format("%.0f", mn), rect.x + 2,
                rect.y + rect.height - 9);

    wxString caption = wxString::Format("%d мин", kHistoryMinutes);
    wxSize cs = dc.GetTextExtent(caption);
    dc.DrawText(caption, rect.x + rect.width - cs.x - 3, rect.y + 1);
}

void DeviceTile::onPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    renderTile(dc);
}

void DeviceTile::drawWarmupIcon(wxDC& dc, const wxRect& r) {
    if (r.IsEmpty()) return;
    wxColour col(160, 160, 160);
    if (warmupState_ == 1) col = wxColour(40, 170, 60);
    else if (warmupState_ == 2) col = kRed;
    const int cx = r.x + r.width / 2;
    const int cy = r.y + r.height / 2;
    const int rad = std::min(r.width, r.height) / 2 - 1;
    dc.SetPen(wxPen(col, 1));
    dc.SetBrush(wxBrush(col));
    dc.DrawCircle(cx, cy, rad);
    // Стрелки часов
    dc.SetPen(wxPen(*wxWHITE, rad >= 8 ? 2 : 1));
    dc.DrawLine(cx, cy, cx, cy - rad + 2);
    dc.DrawLine(cx, cy, cx + rad - 2, cy);
}

void DeviceTile::renderTile(wxDC& dc) {
    const wxSize sz = GetClientSize();
    const int W = sz.x, H = sz.y;
    if (W <= 0 || H <= 0) return;
    warmupIconRect_ = wxRect();

    dc.SetBackground(wxBrush(wxColour(250, 250, 250)));
    dc.Clear();

    dc.SetPen(wxPen(wxColour(200, 200, 200), 1));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRectangle(0, 0, W, H);

    // Выключатель обслуживания виден всегда: им же печь включают обратно.
    // Полоса «выключатель + время» — одна строка над кнопками.
    const int switchEndX = drawServiceSwitch(dc);

    // Печь не обслуживается: место на экране сохраняем, но ничего не показываем
    if (!service_) {
        const int pad0 = 6;

        wxString offTitle = wxString::Format("%d. ", deviceId_);
        offTitle += deviceName_.IsEmpty() ? wxString("Печь") : deviceName_;

        dc.SetFont(wxFont(12, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        dc.SetTextForeground(wxColour(120, 120, 120));
        dc.DrawText(offTitle, pad0, pad0);
        int yy = pad0 + 24;

        dc.SetFont(wxFont(13, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        dc.SetTextForeground(wxColour(150, 150, 150));
        dc.DrawText("Отключена", pad0, yy);
        yy += 24;

        dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(wxColour(150, 150, 150));
        drawWrappedText(dc,
            "Печь не опрашивается: тревоги о потере связи нет, в списках для "
            "загрузки программ она не предлагается.\n\n"
            "Когда включите печь, переведите выключатель внизу плитки вправо.",
            pad0, yy, W - pad0 * 2, 13, H - kButtonsH - pad0);

        // Часики — в нижней строке, где у включённой печи время опроса.
        dc.SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        const int clockSize = std::max(14, dc.GetTextExtent("00:00:00").y + 1);
        const int bandTop = H - kButtonsH;
        warmupIconRect_ = wxRect(W - pad0 - clockSize,
                                 bandTop + (kBandH - clockSize) / 2,
                                 clockSize, clockSize);
        drawWarmupIcon(dc, warmupIconRect_);
        return;
    }

    const int pad = 6;
    int y = pad;

    // ===== Строка 1: имя печи слева, состояние справа =====
    wxString title = wxString::Format("%d. ", deviceId_);
    title += deviceName_.IsEmpty() ? wxString("Печь") : deviceName_;

    // Статус меряем первым: имя обрезается под оставшееся место
    dc.SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    wxString mtext;
    const bool preheating = state_.connected && state_.pid_test_no > 0 && state_.pid_test_phase == 1;
    const bool testing = state_.connected && state_.pid_test_no > 0 && state_.pid_test_phase != 1;
    if (preheating)                        mtext = "Прогрев";
    else if (testing)                      mtext = "Калибровка ПИД";
    else if (state_.connected)             mtext = modeText(state_.mode);
    else if (linkActive_ && !linkExpired_) mtext = "Соединение...";
    else                                   mtext = "Нет связи";
    const wxSize ms = dc.GetTextExtent(mtext);

    dc.SetFont(wxFont(12, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    dc.SetTextForeground(wxColour(30, 30, 30));

    const int titleAvail = W - pad * 2 - ms.x - 10;
    wxString shownTitle = title;
    while (shownTitle.length() > 1 && dc.GetTextExtent(shownTitle).x > titleAvail)
        shownTitle = shownTitle.Left(shownTitle.length() - 1);
    if (shownTitle.length() < title.length())
        shownTitle = shownTitle.Left(shownTitle.length() - 1) + "...";

    const wxSize nameSz = dc.GetTextExtent(shownTitle);
    dc.DrawText(shownTitle, pad, y);

    wxColour statusColour = kGray;
    if (preheating)                        statusColour = wxColour(140, 70, 190);
    else if (testing)                      statusColour = kTesting;
    else if (state_.connected)             statusColour = modeColor(state_.mode);
    else if (linkActive_ && !linkExpired_) statusColour = kYellow;
    dc.SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    dc.SetTextForeground(statusColour);
    const int statusY = y + (nameSz.y - ms.y) / 2;
    dc.DrawText(mtext, W - pad - ms.x, statusY);
    drawStatusBadge(dc, W - pad - ms.x - 9, statusY + ms.y / 2, 4);

    y += std::max(nameSz.y, ms.y) + 3;

    // ===== Строка 2: температура и параметры, как на графике телеметрии =====
    dc.SetFont(wxFont(20, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                      wxFONTWEIGHT_BOLD));
    const wxString tempStr = state_.connected
        ? wxString::Format("%.1f °C", state_.temperature) : wxString("-");
    const wxSize ts = dc.GetTextExtent(tempStr);

    // Те же три строки и цвета, что в легенде телеметрии: Уст./Мгнв./Мощн.
    wxString paramText[3];
    const wxColour paramCol[3] = {
        wxColour(45, 110, 210), wxColour(0, 135, 65), wxColour(150, 80, 180)
    };
    if (state_.connected) {
        paramText[0] = state_.has_target_setpoint
            ? wxString::Format("Уст.: %.1f °C", state_.target_setpoint)
            : wxString("Уст.: —");
        paramText[1] = state_.has_setpoint
            ? wxString::Format("Мгнв.: %.1f °C", state_.setpoint)
            : wxString("Мгнв.: —");
        paramText[2] = wxString::Format("Мощн.: %.1f %%", state_.output / 10.0);
    } else {
        paramText[0] = "Уст.: —";
        paramText[1] = "Мгнв.: —";
        paramText[2] = "Мощн.: —";
    }

    // На широкой плитке три строки стоят сразу под статусом справа от
    // температуры; на узкой — шрифт чуть уменьшается, а если места совсем
    // нет, параметры переносятся под температуру.
    int paramPt = 10;
    wxFont paramFont(paramPt, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                     wxFONTWEIGHT_BOLD);
    int paramW = 0, paramLineH = 0;
    auto measureParams = [&]() {
        dc.SetFont(paramFont);
        paramW = 0; paramLineH = 0;
        for (int i = 0; i < 3; ++i) {
            const wxSize s = dc.GetTextExtent(paramText[i]);
            paramW = std::max(paramW, s.x);
            paramLineH = std::max(paramLineH, s.y);
        }
    };
    measureParams();
    const int colGap = 8;
    int leftW = W - pad * 2 - paramW - colGap;
    while (paramPt > 8 && leftW < ts.x + 4) {
        --paramPt;
        paramFont.SetPointSize(paramPt);
        measureParams();
        leftW = W - pad * 2 - paramW - colGap;
    }
    const bool sideBySide = (leftW >= ts.x + 4);
    const int paramGap = 1;
    const int paramBlockH = paramLineH * 3 + paramGap * 2;
    const int rowTop = y;
    int stepY = rowTop;
    int stepW = W - pad * 2;

    if (sideBySide) {
        dc.SetFont(wxFont(20, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        dc.SetTextForeground(state_.connected ? tempColour(state_.temperature) : kGray);
        dc.DrawText(tempStr, pad + std::max(0, (leftW - ts.x) / 2), rowTop);
        int py = rowTop;
        for (int i = 0; i < 3; ++i) {
            dc.SetFont(paramFont);
            dc.SetTextForeground(paramCol[i]);
            const wxSize s = dc.GetTextExtent(paramText[i]);
            dc.DrawText(paramText[i], W - pad - s.x, py);
            py += paramLineH + paramGap;
        }
        stepY = rowTop + ts.y + 2;
        stepW = leftW;
        y = std::max(rowTop + paramBlockH, stepY + 17) + 2;
    } else {
        dc.SetFont(wxFont(20, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD));
        dc.SetTextForeground(state_.connected ? tempColour(state_.temperature) : kGray);
        dc.DrawText(tempStr, (W - ts.x) / 2, rowTop);
        int py = rowTop + ts.y + 2;
        for (int i = 0; i < 3; ++i) {
            dc.SetFont(paramFont);
            dc.SetTextForeground(paramCol[i]);
            const wxSize s = dc.GetTextExtent(paramText[i]);
            dc.DrawText(paramText[i], W - pad - s.x, py);
            py += paramLineH + paramGap;
        }
        stepY = py + 2;
        stepW = W - pad * 2;
        y = stepY + 17 + 2;
    }

    const int line2W = stepW;

    if (state_.connected && state_.mode == 1 &&
        state_.program >= 1 && state_.program <= 3) {
        const auto& steps = state_.slotSteps[state_.program - 1];
        const Step* cur = nullptr;
        int total = 0;
        for (const auto& s : steps) {
            if (s.temp > 0) ++total;
            if (s.number == state_.step && s.temp > 0) cur = &s;
        }

        if (cur) {
            // Собираем по частям: на узкой плитке оставляем «шаг» и «нагрев»,
            // выдержку отбрасываем — лучше меньше текста, чем наложение
            wxString line = wxString::Format("шаг %d/%d", state_.step, total);
            const wxString partRate = wxString::Format(" · нагрев %d мин",
                                                       cur->rate_min);
            const wxString partHold = wxString::Format(" · выдержка %d мин",
                                                       cur->hold_min);

            dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                              wxFONTWEIGHT_NORMAL));
            if (dc.GetTextExtent(line + partRate + partHold).x <= line2W)
                line += partRate + partHold;
            else if (dc.GetTextExtent(line + partRate).x <= line2W)
                line += partRate;
            else if (dc.GetTextExtent(line).x > line2W)
                dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                                  wxFONTWEIGHT_NORMAL));

            dc.SetTextForeground(wxColour(90, 90, 90));
            dc.DrawText(line, pad, stepY);
        }
    }

    // --- Таблица программ ---
    y += drawPrograms(dc, pad, y, W - pad * 2) + 4;

    // --- График ---
    const int graphBottom = H - kButtonsH - pad;

    if (graphBottom > y + 16) {
        graphRect_ = wxRect(pad, y, W - pad * 2, graphBottom - y);
        drawSparkline(dc, graphRect_);
    } else {
        graphRect_ = wxRect();
    }

    // --- Полоса над кнопками: время справа, ошибка между выключателем и ним ---
    const int bandTop = H - kButtonsH;

    // Время и часики планировщика — одной строкой, шрифт как у статуса.
    const wxFont timeFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                          wxFONTWEIGHT_BOLD);
    dc.SetFont(timeFont);
    const wxSize clockSample = dc.GetTextExtent("00:00:00");
    const int clockSize = std::max(14, clockSample.y + 1);
    const int clockGap = 4;
    int timeW = 0;
    if (!state_.lastUpdate.empty()) {
        wxDateTime last;
        last.ParseFormat(wxString::FromUTF8(state_.lastUpdate), "%Y-%m-%d %H:%M:%S");
        const bool fresh = last.IsValid() &&
                           (wxDateTime::Now() - last).GetSeconds() < 15;

        dc.SetFont(timeFont);
        dc.SetTextForeground(fresh ? wxColour(120, 120, 120) : kRed);
        wxString t = wxString::FromUTF8(state_.lastUpdate);
        if (t.length() >= 19) t = t.Mid(11);
        wxSize tsz = dc.GetTextExtent(t);
        timeW = tsz.x;
        dc.DrawText(t, W - pad - tsz.x, bandTop + (kBandH - tsz.y) / 2);
    }

    // Часики — слева от времени; если времени ещё нет, у правого края.
    int clockX = W - pad - timeW - clockSize;
    if (timeW > 0) clockX -= clockGap;
    warmupIconRect_ = wxRect(clockX, bandTop + (kBandH - clockSize) / 2,
                             clockSize, clockSize);
    drawWarmupIcon(dc, warmupIconRect_);
    timeW += clockSize + (timeW > 0 ? clockGap : 0);

    // Полоска восстановления связи: ползёт вправо, поверх мигает надпись.
    // Время вышло — полоска залита красным (и звучит сигнал).
    if (linkActive_ && (W - pad - timeW - 8) - switchEndX > 60) {
        const int barLeft  = switchEndX;
        const int barRight = W - pad - timeW - 8;
        const int barH     = 12;
        const int barY     = bandTop + (kBandH - barH) / 2;

        const wxRect bar(barLeft, barY, barRight - barLeft, barH);
        dc.SetPen(wxPen(wxColour(185, 185, 185)));
        dc.SetBrush(*wxWHITE_BRUSH);
        dc.DrawRoundedRectangle(bar, 3);

        double frac = 0.0;
        if (linkTotalSec_ > 0 && linkSince_.IsValid()) {
            frac = (wxDateTime::Now() - linkSince_).GetSeconds().ToDouble()
                   / linkTotalSec_;
        }
        if (linkExpired_ || linkTotalSec_ == 0) frac = 1.0;
        if (frac < 0.0) frac = 0.0;
        if (frac > 1.0) frac = 1.0;

        const int fillW = static_cast<int>(frac * (bar.width - 2));
        if (fillW > 0) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(linkExpired_ ? kRed : wxColour(90, 170, 90)));
            dc.DrawRoundedRectangle(bar.x + 1, bar.y + 1, fillW, bar.height - 2, 2);
        }

        const wxString barText = linkExpired_ ? "Нет связи" : "Соединение...";
        if (linkExpired_ || blinkOn_) {
            dc.SetFont(wxFont(7, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                              wxFONTWEIGHT_BOLD));
            const wxSize tsz = dc.GetTextExtent(barText);
            const int tx = bar.x + (bar.width - tsz.x) / 2;
            const int ty = bar.y + (bar.height - tsz.y) / 2;

            if (linkExpired_) {
                dc.SetTextForeground(*wxWHITE);
                dc.DrawText(barText, tx, ty);
            } else {
                // Белый «ореол»: надпись читается и на залитой части, и на пустой
                dc.SetTextForeground(*wxWHITE);
                dc.DrawText(barText, tx - 1, ty);
                dc.DrawText(barText, tx + 1, ty);
                dc.SetTextForeground(wxColour(40, 40, 40));
                dc.DrawText(barText, tx, ty);
            }
        }
    } else if (!state_.error.empty()) {
        dc.SetFont(wxFont(7, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_ITALIC,
                          wxFONTWEIGHT_NORMAL));
        dc.SetTextForeground(kRed);
        const wxString full = wxString::FromUTF8(state_.error);
        wxString e = full;
        const int availW = W - pad - timeW - 8 - switchEndX;
        if (availW > 30) {
            while (e.length() > 3 && dc.GetTextExtent(e).x > availW)
                e = e.Left(e.length() - 1);
            if (e.length() < full.length()) e += "...";
            const wxSize es = dc.GetTextExtent(e);
            dc.DrawText(e, switchEndX, bandTop + (kBandH - es.y) / 2);
        }
    }
}
