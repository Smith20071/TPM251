#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include "data/Models.h"
#include "data/PartRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"

class PartDialog : public wxDialog {
public:
    PartDialog(wxWindow* parent,
               PartRepository&     repo,
               MaterialRepository& materials,
               ModeRepository&     modes,
               CoolingRepository&  cooling,
               DefaultRepository&  defaults);

private:
    void createControls();
    void reloadList();
    void updateButtons();
    Part* selectedPart();

    void onAdd(wxCommandEvent&);
    void onCopy(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    PartRepository&     repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  cooling_;
    DefaultRepository&  defaults_;

    std::vector<Part> items_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnCopy_;
    wxButton*   btnEdit_;
    wxButton*   btnRemove_;
    wxButton*   btnClose_;
};