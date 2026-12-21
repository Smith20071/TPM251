#include "ui/LoginDialog.h"
#include "data/UserRepository.h"
#include "app/App.h"
#include "ui/AppIcon.xpm"
#include "utils/HelpManager.h"

LoginDialog::LoginDialog(wxWindow* parent, const wxString& lastName)
    : wxDialog(parent, wxID_ANY, "Вход в HeatControl",
               wxDefaultPosition, wxSize(380, 240))
{
    SetIcon(wxIcon(app_xpm));

    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxFlexGridSizer* grid = new wxFlexGridSizer(2, 2, 8, 8);
    grid->AddGrowableCol(1, 1);

    grid->Add(new wxStaticText(this, wxID_ANY, "Имя:"),
              0, wxALIGN_CENTER_VERTICAL);
    nameCtrl_ = new wxTextCtrl(this, wxID_ANY, lastName);
    nameCtrl_->SetToolTip("Имя пользователя (логин). По умолчанию — последний вошедший.");
    grid->Add(nameCtrl_, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, "Пароль:"),
              0, wxALIGN_CENTER_VERTICAL);
    passCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                               wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD);
    passCtrl_->SetToolTip("Пароль пользователя. Регистр букв важен. По умолчанию admin/admin.");
    grid->Add(passCtrl_, 1, wxEXPAND);

    v->Add(grid, 0, wxEXPAND | wxALL, 12);

    wxSizer* buttons = CreateButtonSizer(wxOK | wxCANCEL);
    v->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    SetSizer(v);

    Bind(wxEVT_BUTTON, &LoginDialog::onOk, this, wxID_OK);
    if (lastName.IsEmpty()) nameCtrl_->SetFocus();
    else                    passCtrl_->SetFocus();
    CentreOnParent();
    HelpManager::bindF1(this, "getting_started");
}

void LoginDialog::onOk(wxCommandEvent&) {
    App* app = dynamic_cast<App*>(wxTheApp);
    if (!app) { EndModal(wxID_CANCEL); return; }

    UserRepository repo(app->db());
    wxString name = nameCtrl_->GetValue().Trim().Trim(false);
    wxString pass = passCtrl_->GetValue();

    if (name.IsEmpty()) {
        wxMessageBox("Введите имя пользователя.", "Вход",
                     wxOK | wxICON_WARNING, this);
        nameCtrl_->SetFocus();
        return;
    }
    if (!repo.authenticate(name.utf8_string(), pass.utf8_string(), user_)) {
        wxMessageBox("Неверное имя или пароль.", "Вход",
                     wxOK | wxICON_ERROR, this);
        passCtrl_->SetValue("");
        passCtrl_->SetFocus();
        return;
    }
    EndModal(wxID_OK);
}
