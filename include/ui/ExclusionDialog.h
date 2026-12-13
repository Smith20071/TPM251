#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/ExclusionRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"

// ============================================================
//  Запрещённые зоны (exclusions): диапазон температур отпуска,
//  в котором оператора предупреждают. Это предупреждение, а не блокировка.
//  canEdit = false — только просмотр (оператор).
// ============================================================
class ExclusionDialog : public wxDialog {
public:
    ExclusionDialog(wxWindow* parent,
                    ExclusionRepository& repo,
                    MaterialRepository&  materials,
                    ModeRepository&      modes,
                    bool canEdit = true);

private:
    void createControls();
    void reloadList();
    void fillList();
    void updateButtons();
    Exclusion* selectedExclusion();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    wxString materialName(int id) const;
    wxString modeName(int id) const;

    ExclusionRepository& repo_;
    MaterialRepository&  materials_;
    ModeRepository&      modes_;
    bool                 canEdit_;

    std::vector<Exclusion> items_;
    std::vector<Material>  materialList_;
    std::vector<Mode>      modeList_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnRemove_;
    wxButton*   btnClose_;
};
