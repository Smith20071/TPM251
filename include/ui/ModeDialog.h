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
    void fillList();        // заполнение списка из filtered_
    void applyFilter();     // поиск по подстроке: items_ -> filtered_
    void applySort();       // сортировка filtered_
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
    void onSearchChanged(wxCommandEvent&);
    void onLeftDown(wxMouseEvent&);
    void onDragMotion(wxMouseEvent&);
    void onDragEnd(wxMouseEvent&);
    void onCaptureLost(wxMouseCaptureLostEvent&);
    void finishDrag(bool save);

    ModeRepository& repo_;
    std::vector<Mode> items_;
    std::vector<Mode> filtered_;
    bool canEdit_ = true;

    wxTextCtrl* searchCtrl_ = nullptr;
    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    // Колонки: 0 Название, 1 Скрыт, 2 Примечание, 3 Закладка.
    // Сортировка по «Названию» — составная: «Порядок», затем название.
    int  sortColumn_ = 0;
    bool sortAsc_    = true;

    bool dragging_   = false;
    bool dragMoved_  = false;
    bool mouseDown_  = false;
    int  pressIndex_ = -1;
    wxPoint pressPoint_;
    int  dragIndex_  = -1;
};
