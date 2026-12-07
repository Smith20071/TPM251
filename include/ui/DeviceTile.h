#pragma once
#include <wx/wx.h>
#include <wx/datetime.h>
#include <deque>
#include <utility>
#include "modbus/DeviceState.h"

wxDECLARE_EVENT(EVT_TILE_TELEMETRY_CLICKED, wxCommandEvent);
wxDECLARE_EVENT(EVT_TILE_LOAD_CLICKED,      wxCommandEvent);
wxDECLARE_EVENT(EVT_TILE_START_CLICKED,     wxCommandEvent);
wxDECLARE_EVENT(EVT_TILE_STOP_CLICKED,      wxCommandEvent);

class DeviceTile : public wxPanel {
public:
    DeviceTile(wxWindow* parent, int deviceId);

    void setState(const DeviceState& state);
    void setDeviceName(const wxString& name);

    int deviceId() const { return deviceId_; }

private:
    void onPaint(wxPaintEvent&);
    void onLeftDown(wxMouseEvent&);
    void onLoadBtn(wxCommandEvent&);
    void onStartBtn(wxCommandEvent&);
    void onStopBtn(wxCommandEvent&);
    void onSize(wxSizeEvent&);

    void layoutButtons();
    void drawStatusBadge(wxDC& dc, int x, int y, int r);
    void drawStepDots(wxDC& dc, int x, int y, int w);
    void drawSparkline(wxDC& dc, const wxRect& rect);

    int                   deviceId_;
    wxString              deviceName_;
    DeviceState           state_;

    // История: (время, температура). Окно — 1 час.
    std::deque<std::pair<wxDateTime, double>> history_;

    wxButton* btnLoad_  = nullptr;
    wxButton* btnStart_ = nullptr;
    wxButton* btnStop_  = nullptr;

    wxRect graphRect_;

    static constexpr int kHistoryMinutes = 60;   // окно 1 час
};