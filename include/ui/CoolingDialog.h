#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include "data/Models.h"
#include "data/CoolingRepository.h"

class CoolingDialog : public wxDialog {
public:
    // canEdit = false — только просмотр (оператор): кнопки правки отключены
    CoolingDialog(wxWindow* parent, CoolingRepository& repo, bool canEdit = true);

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void updateButtons();
    Cooling* selectedCooling();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onHide(wxCommandEvent&);
    void onRestore(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onItemActivated(wxListEvent&);

    CoolingRepository& repo_;
    std::vector<Cooling> items_;
    bool canEdit_ = true;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;
};
