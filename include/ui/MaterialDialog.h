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
    void fillList();        // только заполнение списка из filtered_ (без БД)
    void applyFilter();     // поиск по подстроке: items_ -> filtered_
    void applySort();       // сортировка filtered_ по sortColumn_/sortAsc_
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
    void onSearchChanged(wxCommandEvent&);
    // Перетаскивание строк (меняет «Порядок»; только при сортировке по нему
    // и без активного поиска)
    void onLeftDown(wxMouseEvent&);
    void onDragMotion(wxMouseEvent&);
    void onDragEnd(wxMouseEvent&);
    void onCaptureLost(wxMouseCaptureLostEvent&);
    void finishDrag(bool save);

    MaterialRepository& repo_;
    std::vector<Material> items_;
    std::vector<Material> filtered_;
    bool canEdit_ = true;

    wxTextCtrl* searchCtrl_ = nullptr;
    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    // Колонки списка: 0 Название, 1 ГОСТ, 2 Группа, 3 Скрыт.
    // Сортировка по «Названию» — составная: сначала «Порядок», затем название.
    int  sortColumn_ = 0;
    bool sortAsc_    = true;

    bool dragging_   = false;
    bool dragMoved_  = false;
    bool mouseDown_  = false;   // кнопка нажата на строке, ждём движения
    int  pressIndex_ = -1;
    wxPoint pressPoint_;
    int  dragIndex_  = -1;   // строка, которую сейчас тащат
};
