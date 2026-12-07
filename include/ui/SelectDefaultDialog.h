#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/DefaultRepository.h"

class SelectDefaultDialog : public wxDialog {
public:
    SelectDefaultDialog(wxWindow* parent,
                        DefaultRepository&  repo,
                        const std::vector<Material>& materials,
                        const std::vector<Mode>&     modes,
                        int initialMaterialId,
                        int initialModeId);

    const Default& selectedDefault() const { return selectedDefault_; }

private:
    void createControls();
    void reloadList();
    void updateButtons();
    Default* selectedItem();

    void onMaterialChanged(wxCommandEvent&);
    void onModeChanged(wxCommandEvent&);
    void onOk(wxCommandEvent&);
    void onCancel(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    DefaultRepository&    repo_;
    std::vector<Material> materials_;
    std::vector<Mode>     modes_;
    std::vector<Default>  items_;

    wxChoice*   materialChoice_;
    wxChoice*   modeChoice_;
    wxListCtrl* list_;
    wxButton*   btnOk_;
    wxButton*   btnCancel_;

    Default selectedDefault_;
    int     initialMaterialId_;
    int     initialModeId_;
};