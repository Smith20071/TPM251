#pragma once
#include <wx/wx.h>
#include <wx/spinctrl.h>
#include "data/Models.h"

// Небольшой диалог редактирования одного шага программы ТРМ251.
class ProgramStepDialog : public wxDialog {
public:
    ProgramStepDialog(wxWindow* parent, int slot, int stepNumber,
                      const Step& initial, bool adding);
    Step result() const;
private:
    wxSpinCtrl* temp_ = nullptr;
    wxSpinCtrl* rate_ = nullptr;
    wxSpinCtrl* hold_ = nullptr;
    int slot_;
    int stepNumber_;
};
