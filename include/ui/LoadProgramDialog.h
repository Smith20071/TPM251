#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/PartRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"

class LoadProgramDialog : public wxDialog {
public:
    LoadProgramDialog(wxWindow* parent,
                      PartRepository&     repo,
                      MaterialRepository& materials,
                      ModeRepository&     modes,
                      CoolingRepository&  cooling,
                      DefaultRepository&  defaults,
                      int deviceId,
                      int currentProgram,
                      int lastPartId);

    const Part& selectedPart() const { return selectedPart_; }
    int         selectedSlot() const { return selectedSlot_; }

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void updateButtons();
    Part* selectedPartPtr();

    // Выделить в списке запись по id (если найдена)
    void selectPartById(int partId);

    // Выделить в списке запись с максимальным updated_at
    void selectLastModified();

    void onOk(wxCommandEvent&);
    void onCancel(wxCommandEvent&);
    void onOpenParts(wxCommandEvent&);
    void onColumnClick(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onSelectionChanged(wxListEvent&);

    PartRepository&     repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  cooling_;
    DefaultRepository&  defaults_;

    int             deviceId_;
    int             currentProgram_;
    int             lastPartId_;
    std::vector<Part> items_;

    wxListCtrl* list_;
    wxChoice*   slotChoice_;
    wxButton*   btnOpenParts_;
    wxButton*   btnOk_;
    wxButton*   btnCancel_;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;

    Part selectedPart_;
    int  selectedSlot_ = 1;
};