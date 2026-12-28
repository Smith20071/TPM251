#pragma once

#include <wx/wx.h>
#include <wx/checkbox.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>
#include <wx/listctrl.h>
#include <wx/stattext.h>
#include <wx/timectrl.h>
#include <vector>
#include "data/Models.h"
#include "services/LogFilter.h"

class LogDialog : public wxDialog {
public:
    explicit LogDialog(wxWindow* parent,
                       int presetDeviceId = -1,
                       bool pidOnly = false);

private:
    void createControls();
    void reloadList();
    void rebuildChoices();
    void applyFilters();
    void fillList();
    void applySort();
    void initializePeriod();
    void setPeriodEnabled(bool enabled);
    LogFilter currentFilter() const;

    int selectedId(wxChoice* choice, const std::vector<int>& ids,
                   int fallback) const;
    void selectId(wxChoice* choice, const std::vector<int>& ids, int id);

    void onRefresh(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onColumnClick(wxListEvent&);
    void onFilterChanged(wxCommandEvent&);
    void onPeriodChanged(wxDateEvent&);
    void onPeriodToggled(wxCommandEvent&);
    void onResetFilters(wxCommandEvent&);
    void onCopy(wxCommandEvent&);
    void onSelectAll(wxCommandEvent&);
    void onListKeyDown(wxKeyEvent&);
    void onListContextMenu(wxContextMenuEvent&);
    void onItemActivated(wxListEvent& event);
    void showEntryDetails(int row);
    void copySelectedRows();
    void selectAllRows();

    wxListCtrl* list_ = nullptr;
    wxChoice* deviceChoice_ = nullptr;
    wxChoice* eventChoice_ = nullptr;
    wxChoice* operatorChoice_ = nullptr;
    wxCheckBox* pidOnlyCheck_ = nullptr;
    wxTextCtrl* searchCtrl_ = nullptr;
    wxCheckBox* periodCheck_ = nullptr;
    wxDatePickerCtrl* dateFromCtrl_ = nullptr;
    wxTimePickerCtrl* timeFromCtrl_ = nullptr;
    wxDatePickerCtrl* dateToCtrl_ = nullptr;
    wxTimePickerCtrl* timeToCtrl_ = nullptr;
    wxStaticText* countLabel_ = nullptr;

    std::vector<LogEntry> allItems_;
    std::vector<LogEntry> items_;
    std::vector<int> deviceIds_;
    std::vector<int> eventIds_;
    std::vector<int> operatorIds_;

    bool updatingControls_ = false;
    bool periodInitialized_ = false;
    int  presetDeviceId_ = -1;
    bool presetPidOnly_ = false;
    bool firstChoices_ = true;
    int  sortColumn_ = 0;   // 0=Время, 1=Устройство, 2=Событие, 3=Оператор, 4=Подробности
    bool sortAsc_    = false; // по умолчанию новые сверху
};
