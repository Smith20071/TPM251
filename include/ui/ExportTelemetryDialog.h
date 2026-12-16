#pragma once
#include <wx/wx.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>
#include <wx/timectrl.h>
#include <wx/choice.h>
#include <vector>
#include <string>

class Database;

// ============================================================
//  Экспорт телеметрии в CSV: печь (или все), период (или весь).
// ============================================================
class ExportTelemetryDialog : public wxDialog {
public:
    ExportTelemetryDialog(wxWindow* parent, Database& db);

private:
    void createControls();
    void updatePeriodState();
    void onPeriodAll(wxCommandEvent&);
    void onBrowse(wxCommandEvent&);
    void onExport(wxCommandEvent&);

    Database& db_;

    std::vector<int>         deviceIds_;
    std::vector<std::string> deviceNames_;
    wxDateTime               dateFrom_;
    wxDateTime               dateTo_;

    wxChoice*        deviceChoice_  = nullptr;
    wxCheckBox*      allPeriod_     = nullptr;
    wxDatePickerCtrl* dateFromCtrl_ = nullptr;
    wxTimePickerCtrl* timeFromCtrl_ = nullptr;
    wxDatePickerCtrl* dateToCtrl_   = nullptr;
    wxTimePickerCtrl* timeToCtrl_   = nullptr;
    wxTextCtrl*      pathCtrl_      = nullptr;
    wxButton*        btnBrowse_     = nullptr;
};
