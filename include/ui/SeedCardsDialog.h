#pragma once

#include <wx/wx.h>
#include <wx/checkbox.h>
#include "services/SeedData.h"

// Одноразовое предложение после обновления программы: заменить в уже
// существующих шаблонах тех. карт только выбранные текстовые поля.
class SeedCardsDialog : public wxDialog {
public:
    SeedCardsDialog(wxWindow* parent, const seeddata::TemplateTextStats& stats);

    bool UpdateNotes() const;
    bool UpdatePurpose() const;

private:
    void updateOkButton();
    void onCheckChanged(wxCommandEvent&);

    wxCheckBox* notesCheck_ = nullptr;
    wxCheckBox* purposeCheck_ = nullptr;
    wxButton* okButton_ = nullptr;
};
