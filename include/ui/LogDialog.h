#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"

class LogDialog : public wxDialog {
public:
    LogDialog(wxWindow* parent);

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void onRefresh(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onColumnClick(wxListEvent&);

    wxListCtrl* list_;
    std::vector<LogEntry> items_;

    int  sortColumn_ = 0;   // 0=Время, 1=Событие, 2=Оператор, 3=Подробности
    bool sortAsc_    = false; // по умолчанию новые сверху
};