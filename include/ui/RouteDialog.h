#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/RouteRepository.h"
#include "data/PartRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"
#include "data/DefaultRouteRepository.h"

class RouteDialog : public wxDialog {
public:
    RouteDialog(wxWindow* parent,
                RouteRepository&        repo,
                PartRepository&         parts,
                MaterialRepository&     materials,
                ModeRepository&         modes,
                CoolingRepository&      cooling,
                DefaultRepository&      defaults,
                DefaultRouteRepository& defaultRoutes);

private:
    void createControls();
    void reloadList();
    void updateButtons();
    Route* selectedRoute();

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    RouteRepository&        repo_;
    PartRepository&         parts_;
    MaterialRepository&     materials_;
    ModeRepository&         modes_;
    CoolingRepository&      cooling_;
    DefaultRepository&      defaults_;
    DefaultRouteRepository& defaultRoutes_;

    std::vector<Route> items_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnRemove_;
    wxButton*   btnClose_;
};