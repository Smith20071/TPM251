#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/spinctrl.h>
#include <vector>
#include <string>
#include "data/Models.h"
#include "data/DefaultRouteRepository.h"
#include "data/DefaultRepository.h"
#include "data/MaterialRepository.h"

// ============================================================
//  Справочные карты-скелеты (default_routes).
//  Оператор (canEdit = false) может только смотреть: кнопки правки
//  отключены, двойной клик открывает карту в режиме просмотра.
// ============================================================
class DefaultRouteDialog : public wxDialog {
public:
    DefaultRouteDialog(wxWindow* parent,
                       DefaultRouteRepository& repo,
                       DefaultRepository&      defaults,
                       MaterialRepository&     materials,
                       bool canEdit = true);

private:
    void createControls();
    void reloadList();
    void fillList();
    void applyFilter();     // поиск и фильтры: items_ -> filtered_
    void applySort();       // сортировка filtered_ по sortColumn_/sortAsc_
    void updateButtons();
    DefaultRoute* selectedRoute();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onCopy(wxCommandEvent&);
    void onHide(wxCommandEvent&);
    void onRestore(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onSearchChanged(wxCommandEvent&);
    void onFilterChanged(wxCommandEvent&);

    DefaultRouteRepository& repo_;
    DefaultRepository&      defaults_;
    MaterialRepository&     materials_;
    bool                    canEdit_;

    std::vector<DefaultRoute> items_;
    std::vector<DefaultRoute> filtered_;
    std::vector<Material>     visibleMaterials_;
    std::vector<Default>      allDefaults_;
    std::vector<std::string>  filterModeNames_;

    wxTextCtrl* searchCtrl_ = nullptr;
    wxChoice*   materialFilter_ = nullptr;
    wxChoice*   modeFilter_ = nullptr;
    wxSpinCtrl* hardFrom_ = nullptr;
    wxSpinCtrl* hardTo_ = nullptr;
    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnCopy_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    // 0 Материал, 1 Название, 2 HRC, 3 Операции, 4 Скрыта
    int  sortColumn_ = 0;
    bool sortAsc_    = true;
};
