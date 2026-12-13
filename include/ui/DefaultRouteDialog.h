#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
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

    DefaultRouteRepository& repo_;
    DefaultRepository&      defaults_;
    MaterialRepository&     materials_;
    bool                    canEdit_;

    std::vector<DefaultRoute> items_;
    std::vector<Material>     visibleMaterials_;
    std::vector<Default>      allDefaults_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnCopy_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;
};
