#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include "data/Models.h"
#include "data/MaterialRepository.h"

class MaterialDialog : public wxDialog {
public:
    // canEdit = false — только просмотр (оператор): кнопки правки отключены
    MaterialDialog(wxWindow* parent, MaterialRepository& repo, bool canEdit = true);

private:
    void createControls();
    void reloadList();      // загрузка из БД + сортировка + заполнение
    void fillList();        // только заполнение списка из items_ (без БД)
    void applySort();       // сортировка items_ по sortColumn_/sortAsc_
    void updateButtons();
    Material* selectedMaterial();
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

    MaterialRepository& repo_;
    std::vector<Material> items_;
    bool canEdit_ = true;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    int  sortColumn_ = 0;   // индекс колонки (0..3)
    bool sortAsc_    = true;
};
