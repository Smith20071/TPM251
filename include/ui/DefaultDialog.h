#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include "data/Models.h"
#include "data/DefaultRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"

class DefaultDialog : public wxDialog {
public:
    DefaultDialog(wxWindow* parent,
                  DefaultRepository&  repo,
                  MaterialRepository& materials,
                  ModeRepository&     modes,
                  CoolingRepository&  cooling);

private:
    void createControls();
    void reloadList();
    void updateButtons();
    Default* selectedDefault();

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onHide(wxCommandEvent&);
    void onRestore(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    DefaultRepository&  repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  cooling_;

    std::vector<Default> items_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;
};