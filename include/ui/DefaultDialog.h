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

    DefaultRepository&  repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  cooling_;
    bool                canEdit_ = true;

    std::vector<Default> items_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;
};
