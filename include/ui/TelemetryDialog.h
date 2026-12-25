#pragma once
#include <wx/wx.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>
#include <wx/timectrl.h>
#include <wx/timer.h>
#include <wx/choice.h>
#include <vector>
#include "data/Models.h"
#include "data/TelemetryRepository.h"
#include "data/Database.h"

class ChartPanel;
class PowerChartPanel;
class OverviewPanel;

class TelemetryDialog : public wxDialog {
public:
    TelemetryDialog(wxWindow* parent,
                    TelemetryRepository& repo,
                    Database& db,
                    int deviceId,
                    const wxString& deviceName);
    ~TelemetryDialog() override;

private:
    void createControls();

    void applyRange(bool resetView = true);  // перечитать точки по текущему диапазону
    void loadIncremental();          // догрузить новые точки (если в live-режиме)
    void rebuildView();
    void rebuildOverview();
    void updateOverviewWindow();     // передать в обзорную полосу границы окна
    void centerViewAt(const wxDateTime& center); // поставить окно на это время
    void clampViewEnd();             // окно не выходит за «С–По»
    wxTimeSpan effectiveWindow() const; // ширина окна с учётом длины периода
    void updateNavigation();
    void updateTestBanner();
    void updatePowerVisibility();
    bool isLiveRange() const;        // «По» близко к now

    void onScaleChanged(wxCommandEvent&);
    void onTempScaleChanged(wxCommandEvent&);
    void onApply(wxCommandEvent&);
    void onRunsClicked(wxCommandEvent&);
    void onNowClicked(wxCommandEvent&);
    void onTimer(wxTimerEvent&);
    void onMouseWheel(wxMouseEvent&);
    void onOverviewClick(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    // Заполнить поля «С»/«По» по заданным датам
    void setRangeControls(const wxDateTime& from, const wxDateTime& to);
    wxDateTime getRangeFrom() const;
    wxDateTime getRangeTo() const;

    // Границы видимого окна: правый край двигается внутри периода «С–По»
    wxDateTime viewFrom() const;

    TelemetryRepository& repo_;
    Database&            db_;
    int                  deviceId_;
    wxString             deviceName_;

    std::vector<TelemetryPoint> data_;
    std::vector<TelemetryPoint> view_;
    std::vector<TelemetryPoint> overview_;

    wxDateTime rangeFrom_;
    wxDateTime rangeTo_;
    wxDateTime viewEnd_;             // правый край окна просмотра
    int        windowMinutes_ = 10;
    wxDateTime lastLoadedTime_;

    wxTimer* timer_ = nullptr;

    // UI
    wxDatePickerCtrl* dateFromCtrl_ = nullptr;
    wxTimePickerCtrl* timeFromCtrl_ = nullptr;
    wxDatePickerCtrl* dateToCtrl_   = nullptr;
    wxTimePickerCtrl* timeToCtrl_   = nullptr;

    wxChoice*         scaleChoice_   = nullptr;
    wxChoice*         tempScaleChoice_ = nullptr;
    int               tempMax_       = 1300;
    wxButton*         btnApply_      = nullptr;
    wxButton*         btnRuns_       = nullptr;
    wxButton*         btnNow_        = nullptr;

    ChartPanel*       chart_         = nullptr;
    PowerChartPanel*  powerChart_    = nullptr;
    wxCheckBox*       powerCheck_    = nullptr;
    OverviewPanel*    overviewPanel_ = nullptr;
    wxStaticText*     statusText_    = nullptr;
    wxStaticText*     testBanner_    = nullptr;
};
