#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/ConnectionRepository.h"

// ============================================================
//  Интерфейсы связи: COM-порты (RTU) и TCP-шлюзы.
//  На одном интерфейсе может быть несколько печей — их адреса
//  задаются в «Настройки → Устройства».
// ============================================================
class ConnectionDialog : public wxDialog {
public:
    ConnectionDialog(wxWindow* parent, ConnectionRepository& repo);
    bool Changed() const { return changed_; }

private:
    void createControls();
    void reloadList();
    void fillList();
    void updateButtons();
    Connection* selectedConnection();
    int  selectedId();                    // id выделенной строки или 0
    void selectById(int id, bool focus);  // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    wxString connectionText(const Connection& c) const;

    ConnectionRepository& repo_;

    std::vector<Connection> items_;
    std::vector<int>        deviceCounts_;   // печей на канале (параллельно items_)
    bool changed_ = false;                  // были ли реально изменения в списке

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnRemove_;
    wxButton*   btnClose_;
};
