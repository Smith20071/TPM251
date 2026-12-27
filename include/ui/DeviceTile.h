#pragma once
#include <wx/wx.h>
#include <wx/datetime.h>
#include <deque>
#include <utility>
#include "modbus/DeviceState.h"

wxDECLARE_EVENT(EVT_TILE_TELEMETRY_CLICKED, wxCommandEvent);
wxDECLARE_EVENT(EVT_TILE_START_CLICKED,     wxCommandEvent);   // extraLong = номер программы
wxDECLARE_EVENT(EVT_TILE_START_FROM_STEP_CLICKED, wxCommandEvent); // extraLong = программа * 10 + шаг
wxDECLARE_EVENT(EVT_TILE_STEP_EDIT_REQUESTED, wxCommandEvent); // extraLong = операция*100 + программа*10 + шаг
wxDECLARE_EVENT(EVT_TILE_STOP_CLICKED,      wxCommandEvent);
wxDECLARE_EVENT(EVT_TILE_SERVICE_CHANGED,   wxCommandEvent);   // extraLong = 1 включить / 0 выключить
wxDECLARE_EVENT(EVT_TILE_WARMUP_CLICKED,    wxCommandEvent);   // int = id печи

// ============================================================
//  Плитка печи. Показывает температуру, состояние и то, что
//  реально загружено в прибор (3 программы), и позволяет
//  запустить нужную программу: «Старт 1/2/3».
// ============================================================
class DeviceTile : public wxPanel {
public:
    DeviceTile(wxWindow* parent, int deviceId);

    void setState(const DeviceState& state);
    void setDeviceName(const wxString& name);

    // Заполнить историю графика из базы при старте программы: иначе
    // линия начинается с момента запуска, хотя печь работала часами
    void preloadHistory(const std::vector<std::pair<wxDateTime, double>>& points);

    // Разрешить/запретить обслуживание (галочка «Обслуживать печь»)
    void setService(bool on);
    bool serviceOn() const { return service_; }

    // Полоска восстановления связи в нижней полосе плитки:
    // active — идёт ожидание, expired — время вышло (полоска красная).
    void setLinkRecovery(bool active, bool expired, int totalSec,
                         const wxDateTime& since);

    // Иконка планировщика «Прогрев печи» рядом с часами:
    // 0 — не запланирован (серая), 1 — взведён/идёт (зелёная), 2 — ошибка (красная).
    void setWarmupState(int state, const wxString& tip);

    // Отрисовать плитку в произвольный DC (в размере клиентской области).
    // Нужно для проверок без показа окна: см. scratch/render_tile.cpp.
    void renderTile(wxDC& dc);

    int deviceId() const { return deviceId_; }

private:
    void onPaint(wxPaintEvent&);
    void onLeftDown(wxMouseEvent&);
    void onMouseMove(wxMouseEvent&);
    void onMouseLeave(wxMouseEvent&);
    void onContextMenu(wxContextMenuEvent&);
    void onStopBtn(wxCommandEvent&);
    void onBlinkTimer(wxTimerEvent&);
    void onSize(wxSizeEvent&);

    void postStart(int slot);
    void postStartFromStep(int slot, int step);
    void postStepEdit(int op, int slot, int step);
    // ПКМ по заполненной ячейке шага: только при связи и режимах Стоп/Завершено.
    bool startFromStepAllowed() const;
    bool stepConfigured(int slot, int step) const;
    bool stepCellAt(const wxPoint& pos, int& slot, int& step) const;
    void clearStepHover();
    void layoutButtons();
    // Выключатель обслуживания: дорожка и положение кружка
    wxRect switchRect() const;
    // Рисует выключатель с подписью; возвращает x сразу после подписи
    int  drawServiceSwitch(wxDC& dc);
    void drawStatusBadge(wxDC& dc, int x, int y, int r);
    // Таблица программ: лампа, ПРГ N, шаг/шагов, уставки с подсветкой
    // текущего шага. Возвращает высоту, которую заняла.
    int  drawPrograms(wxDC& dc, int x, int y, int w);
    void drawSparkline(wxDC& dc, const wxRect& rect);
    void drawWarmupIcon(wxDC& dc, const wxRect& rect);

    int                   deviceId_;
    wxString              deviceName_;
    DeviceState           state_;

    // История: (время, температура). Окно — 1 час.
    std::deque<std::pair<wxDateTime, double>> history_;

    wxButton* btnStart_[3] = { nullptr, nullptr, nullptr };
    wxButton* btnStop_ = nullptr;

    // false — печь не обслуживается: не опрашивается, плитка остаётся на месте
    bool service_ = true;
    bool mouseOverSwitch_ = false;
    wxRect stepRects_[3][5];
    int hoverStepSlot_ = 0;   // 0 = нет наведённой ячейки; иначе 1..3
    int hoverStepNumber_ = 0; // 1..5
    wxString stepToolTip_;

    // Восстановление связи: прогресс-полоска и мигающая надпись
    bool       linkActive_   = false;
    bool       linkExpired_  = false;
    int        linkTotalSec_ = 0;
    wxDateTime linkSince_;
    bool       blinkOn_ = true;
    wxTimer    blinkTimer_;

    wxRect graphRect_;

    int      warmupState_ = 0;
    wxString warmupTip_;
    wxRect   warmupIconRect_;

    static constexpr int kHistoryMinutes = 60;   // окно 1 час
};
