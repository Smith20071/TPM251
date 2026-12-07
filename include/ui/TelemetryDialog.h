#pragma once
#include <wx/wx.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>      // для wxDateEvent
#include <wx/timer.h>
#include <vector>
#include "data/Models.h"
#include "data/TelemetryRepository.h"

class ChartPanel;
class OverviewPanel;

class TelemetryDialog : public wxDialog {
public:
    TelemetryDialog(wxWindow* parent,
                    TelemetryRepository& repo,
                    int deviceId,
                    const wxString& deviceName);
    ~TelemetryDialog() override;

private:
    void createControls();

    void loadDay(const wxDateTime& date);
    void loadIncremental();
    void rebuildView();
    void rebuildOverview();
    void updateNavigation();
    void setWindowEnd(const wxDateTime& t, bool userAction);
    bool isCurrentDay() const;

    void onScaleChanged(wxCommandEvent&);
    void onDateChanged(wxDateEvent&);
    void onNowClicked(wxCommandEvent&);
    void onTimer(wxTimerEvent&);
    void onMouseWheel(wxMouseEvent&);
    void onOverviewClick(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    TelemetryRepository& repo_;
    int                  deviceId_;
    wxString             deviceName_;

    std::vector<TelemetryPoint> data_;
    std::vector<TelemetryPoint> view_;
    std::vector<TelemetryPoint> overview_;

    wxDateTime selectedDate_;
    wxDateTime windowEnd_;
    int        windowMinutes_ = 10;
    bool       autoFollow_    = true;
    wxDateTime lastLoadedTime_;

    wxTimer* timer_ = nullptr;

    wxChoice*         scaleChoice_    = nullptr;
    wxDatePickerCtrl* datePicker_     = nullptr;
    wxButton*         btnNow_         = nullptr;
    ChartPanel*       chart_          = nullptr;
    OverviewPanel*    overviewPanel_  = nullptr;
    wxStaticText*     statusText_     = nullptr;
};