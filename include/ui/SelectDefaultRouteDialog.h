#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/DefaultRouteRepository.h"
#include "data/MaterialRepository.h"

class SelectDefaultRouteDialog : public wxDialog {
public:
    SelectDefaultRouteDialog(wxWindow* parent,
                             DefaultRouteRepository& repo,
                             int materialId,
                             int targetHardness);

    const DefaultRoute& selectedRoute() const { return selectedRoute_; }

private:
    void createControls();
    void reloadList();
    void applySort();
    void fillList();
    void updateButtons();
    DefaultRoute* selectedRoutePtr();

    void onColumnClick(wxListEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onOk(wxCommandEvent&);
    void onCancel(wxCommandEvent&);

    DefaultRouteRepository& repo_;
    int materialId_;
    int targetHardness_;

    std::vector<DefaultRoute> items_;

    wxListCtrl* list_;
    wxButton*   btnOk_;
    wxButton*   btnCancel_;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;

    DefaultRoute selectedRoute_;
};