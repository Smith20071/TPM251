#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/DeviceRepository.h"
#include "data/ConnectionRepository.h"

class PidTestController;
class DeviceManager;
class Database;

class DeviceDialog : public wxDialog {
public:
    DeviceDialog(wxWindow* parent,
                 DeviceRepository&     repo,
                 ConnectionRepository& connections,
                 PidTestController*    pidController = nullptr,
                 DeviceManager*        deviceManager = nullptr,
                 Database*             db = nullptr,
                 bool                  isAdmin = false);
    bool Changed() const { return changed_; }

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void updateButtons();
    void updateConflictSummary();
    void wrapConflictSummary();
    Device* selectedDevice();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onEdit(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onSize(wxSizeEvent&);

    wxString connectionName(int connectionId) const;
    wxString connectionState(int connectionId) const;

    DeviceRepository&     repo_;
    ConnectionRepository& connectionsRepo_;
    PidTestController*    pidController_ = nullptr;
    DeviceManager*        deviceManager_ = nullptr;
    Database*             db_ = nullptr;
    bool                  isAdmin_ = false;

    std::vector<Device>     items_;
    std::vector<Connection> connections_;
    bool changed_ = false;                  // была ли сохранена правка устройства

    wxListCtrl* list_;
    wxButton*   btnEdit_;
    wxButton*   btnClose_;
    wxStaticText* conflictSummary_ = nullptr;
    wxString summaryRaw_;
    int summaryWrapWidth_ = -1;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;
};
