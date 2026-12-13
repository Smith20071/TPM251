#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/CurveRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"

// ============================================================
//  Точки отпуска (curves): «температура отпуска -> твёрдость».
//  По ним строится график на вкладке «Точки» и считается температура
//  по целевой твёрдости.
//  canEdit = false — только просмотр (оператор).
// ============================================================
class CurveDialog : public wxDialog {
public:
    CurveDialog(wxWindow* parent,
                CurveRepository&    repo,
                MaterialRepository& materials,
                ModeRepository&     modes,
                bool canEdit = true);

private:
    void createControls();
    void reloadList();
    void applyFilter();
    void fillList();
    void updateButtons();
    CurvePoint* selectedPoint();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onFilterChanged(wxCommandEvent&);

    wxString materialName(int id) const;
    wxString modeName(int id) const;

    CurveRepository&    repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    bool                canEdit_;

    std::vector<CurvePoint> items_;
    std::vector<CurvePoint> filtered_;
    std::vector<Material>   materialList_;
    std::vector<Mode>       modeList_;

    wxChoice*     materialFilter_;
    wxChoice*     modeFilter_;
    wxStaticText* countLabel_;
    wxListCtrl*   list_;
    wxButton*     btnAdd_;
    wxButton*     btnEdit_;
    wxButton*     btnRemove_;
    wxButton*     btnClose_;
};
