#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/spinctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/RouteRepository.h"
#include "data/PartRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"
#include "data/DefaultRouteRepository.h"
#include "data/CurveRepository.h"
#include "data/ExclusionRepository.h"
#include "modbus/DeviceManager.h"

class RouteDialog : public wxDialog {
public:
    RouteDialog(wxWindow* parent,
                RouteRepository&        repo,
                PartRepository&         parts,
                MaterialRepository&     materials,
                ModeRepository&         modes,
                CoolingRepository&      cooling,
                DefaultRepository&      defaults,
                DefaultRouteRepository& defaultRoutes,
                DeviceManager*          devices = nullptr,
                const std::vector<Device>& furnaces = std::vector<Device>(),
                CurveRepository*        curves = nullptr,
                ExclusionRepository*    exclusions = nullptr,
                bool exportMode = false);   // режим «Экспорт карт»

private:
    void createControls();
    void reloadList();
    void applyFilters();
    void applySort();
    void fillList();
    void updateButtons();
    Route* selectedRoute();
    int  selectedId();                     // id выделенной карты или 0
    void selectById(int id, bool focus);   // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onCopy(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onLoadRoute(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onFilterText(wxCommandEvent&);
    void onFilterChanged(wxCommandEvent&);
    void onColumnClick(wxListEvent&);
    void onExport(wxCommandEvent&);
    void onPrint(wxCommandEvent&);

    RouteRepository&        repo_;
    PartRepository&         parts_;
    MaterialRepository&     materials_;
    ModeRepository&         modes_;
    CoolingRepository&      cooling_;
    DefaultRepository&      defaults_;
    DefaultRouteRepository& defaultRoutes_;
    DeviceManager*          devices_ = nullptr;
    std::vector<Device>     furnaces_;
    CurveRepository*        curves_ = nullptr;
    ExclusionRepository*    exclusions_ = nullptr;

    std::vector<Route>    items_;
    std::vector<Route>    filtered_;
    std::vector<Material> visibleMaterials_;

    wxTextCtrl* nameFilter_;
    wxChoice*   materialFilter_;
    wxSpinCtrl* hardFrom_;
    wxSpinCtrl* hardTo_;
    wxListCtrl* list_;
    wxChoice*   furnaceChoice_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnCopy_;
    wxButton*   btnRemove_;
    wxButton*   btnLoad_;
    wxButton*   btnClose_;
    wxButton*   btnExport_ = nullptr;
    wxButton*   btnPrint_  = nullptr;
    bool        exportMode_ = false;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;
};
