#pragma once

#include <wx/wx.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>
#include <wx/spinctrl.h>
#include <wx/timectrl.h>

#include "data/Models.h"

enum class WarmupDialogAction { None, Start, Save };

struct WarmupDialogResult {
    int       temp = 400;
    int       rampMin = 60;
    int       holdMin = 120;
    int       extraMin = 20;
    int       slot = 3;
    int       readyMinOfDay = 510;
    long long readyAt = 0;
    long long startAt = 0;
    WarmupDialogAction action = WarmupDialogAction::None;
};

// Форма «Прогрев печи» для конкретной печи. Редактирует и сохраняет
// только параметры прогрева; саму запись в прибор делает планировщик.
class WarmupDialog : public wxDialog {
public:
    WarmupDialog(wxWindow* parent, const wxString& deviceName,
                 const Device& device, const WarmupTask* currentTask);

    WarmupDialogResult result() const { return result_; }

private:
    bool computeTimes(long long& readyAt, long long& startAt,
                      int* readyMinOfDay = nullptr) const;
    void updatePreview();
    bool validateAndCollect();
    void onStart(wxCommandEvent& event);
    void onSave(wxCommandEvent& event);

    Device device_;
    wxSpinCtrl*       temp_ = nullptr;
    wxSpinCtrl*       ramp_ = nullptr;
    wxSpinCtrl*       hold_ = nullptr;
    wxSpinCtrl*       extra_ = nullptr;
    wxChoice*         slot_ = nullptr;
    wxDatePickerCtrl* date_ = nullptr;
    wxTimePickerCtrl* time_ = nullptr;
    wxStaticText*     preview_ = nullptr;

    WarmupDialogResult result_;
};
