#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/DeviceRepository.h"

class DeviceDialog : public wxDialog {
public:
    DeviceDialog(wxWindow* parent, DeviceRepository& repo);

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void updateButtons();
    Device* selectedDevice();

    void onEdit(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onItemActivated(wxListEvent&);

    DeviceRepository& repo_;
    std::vector<Device> items_;

    wxListCtrl* list_;
    wxButton*   btnEdit_;
    wxButton*   btnClose_;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;
};