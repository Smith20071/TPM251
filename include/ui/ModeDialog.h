#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include "data/Models.h"
#include "data/ModeRepository.h"

class ModeDialog : public wxDialog {
public:
    // canEdit = false — только просмотр (оператор): кнопки правки отключены
    ModeDialog(wxWindow* parent, ModeRepository& repo, bool canEdit = true);

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void updateButtons();
    Mode* selectedMode();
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

    ModeRepository& repo_;
    std::vector<Mode> items_;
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
