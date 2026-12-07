#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include "data/Models.h"
#include "data/UserRepository.h"

class UserDialog : public wxDialog {
public:
    UserDialog(wxWindow* parent, UserRepository& repo, const User& currentUser);

private:
    void createControls();
    void reloadList();
    void fillList();
    void applySort();
    void updateButtons();
    User* selectedUser();

    void onAdd(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onChangePassword(wxCommandEvent&);
    void onHide(wxCommandEvent&);
    void onRestore(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onItemActivated(wxListEvent&);

    UserRepository& repo_;
    User            currentUser_;
    std::vector<User> items_;

    wxListCtrl* list_;
    wxButton*   btnAdd_;
    wxButton*   btnEdit_;
    wxButton*   btnPassword_;
    wxButton*   btnHide_;
    wxButton*   btnRestore_;
    wxButton*   btnClose_;

    int  sortColumn_ = 0;   // 0=Имя, 1=Админ, 2=Скрыт, 3=Примечание
    bool sortAsc_    = true;
};