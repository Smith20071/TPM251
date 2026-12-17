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
    // canEdit = false — только просмотр (оператор): кнопки правки отключены
    DefaultDialog(wxWindow* parent,
                  DefaultRepository&  repo,
                  MaterialRepository& materials,
                  ModeRepository&     modes,
                  CoolingRepository&  cooling,
                  bool canEdit = true);

private:
    void createControls();
    void reloadList();
    void fillList();        // заполнение списка из filtered_
    void applyFilter();     // поиск и фильтры: items_ -> filtered_
    void applySort();       // сортировка filtered_ по sortColumn_/sortAsc_
    void updateButtons();
    Default* selectedDefault();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onHide(wxCommandEvent&);
    void onRestore(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onSearchChanged(wxCommandEvent&);
    void onFilterChanged(wxCommandEvent&);

    DefaultRepository&  repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  cooling_;
    bool                canEdit_ = true;

    std::vector<Default> items_;
    std::vector<Default> filtered_;
    std::vector<Material> filterMaterials_;
    std::vector<Mode>     filterModes_;
    std::vector<Cooling>  filterCoolings_;

    wxTextCtrl* searchCtrl_ = nullptr;
    wxChoice*   materialFilter_ = nullptr;
    wxChoice*   modeFilter_ = nullptr;
    wxChoice*   coolingFilter_ = nullptr;
    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    int  sortColumn_ = 0;   // 0 Имя шаблона, 1 Материал, 2 Режим, 3 Среда, 4 Скрыт
    bool sortAsc_    = true;
};
