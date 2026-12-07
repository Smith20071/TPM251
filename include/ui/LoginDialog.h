#pragma once
#include <wx/wx.h>
#include "data/Models.h"

class LoginDialog : public wxDialog {
public:
    LoginDialog(wxWindow* parent, const wxString& lastName);

    const User& user() const { return user_; }

private:
    void onOk(wxCommandEvent&);

    wxTextCtrl* nameCtrl_;
    wxTextCtrl* passCtrl_;
    User        user_;
};