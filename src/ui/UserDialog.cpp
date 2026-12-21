#include "ui/UserDialog.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: редактирование пользователя
// ============================================================
namespace {

class EditUserDialog : public wxDialog {
public:
    EditUserDialog(wxWindow* parent, User& u, bool isNew, bool isSelf)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый пользователь" : "Редактирование пользователя",
                   wxDefaultPosition, wxSize(440, 320),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
        , u_(u)
        , isSelf_(isSelf)
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* grid = new wxFlexGridSizer(3, 2, 8, 8);
        grid->AddGrowableCol(1, 1);
        grid->AddGrowableRow(2, 1);   // «Примечание» тянется вместе с окном

        grid->Add(new wxStaticText(this, wxID_ANY, "Имя:"),
                  0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(u_.name));
        grid->Add(nameCtrl_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Права:"),
                  0, wxALIGN_CENTER_VERTICAL);
        isAdminCheck_ = new wxCheckBox(this, wxID_ANY, "Администратор");
        isAdminCheck_->SetValue(u_.is_admin);
        if (isSelf_) isAdminCheck_->Disable();
        grid->Add(isAdminCheck_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Примечание:"),
                  0, wxALIGN_TOP);
        notesField_ = new NotesField(this, wxSize(-1, 120));
        notesField_->setNote(wxString::FromUTF8(u_.notes));
        grid->Add(notesField_, 1, wxEXPAND);

        v->Add(grid, 1, wxEXPAND | wxALL, 12);

        if (isSelf_) {
            wxStaticText* warn = new wxStaticText(this, wxID_ANY,
                "Это ваша учётная запись: снять права администратора нельзя.");
            wxFont f = warn->GetFont();
            f.SetStyle(wxFONTSTYLE_ITALIC);
            warn->SetFont(f);
            warn->SetForegroundColour(wxColour(120, 120, 120));
            v->Add(warn, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);
        }

        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
               wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditUserDialog::onOk, this, wxID_OK);
        nameCtrl_->SetFocus();
        WindowState::attach(this, "dlg.edit_user",
                            wxSize(440, 320), wxSize(420, 280));
        HelpManager::bindF1(this, "users");
    }

private:
    void onOk(wxCommandEvent&) {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Имя не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return;
        }
        u_.name     = name.utf8_string();
        u_.is_admin = isAdminCheck_->GetValue();
        u_.notes    = notesField_->note().utf8_string();
        EndModal(wxID_OK);
    }

    User&       u_;
    bool        isSelf_;
    wxTextCtrl* nameCtrl_;
    wxCheckBox* isAdminCheck_;
    NotesField* notesField_ = nullptr;
};

// ============================================================
//  Вспомогательный диалог: смена пароля
// ============================================================
class ChangePasswordDialog : public wxDialog {
public:
    ChangePasswordDialog(wxWindow* parent, const wxString& userName)
        : wxDialog(parent, wxID_ANY,
                   wxString::Format("Смена пароля: %s", userName),
                   wxDefaultPosition, wxSize(400, 220))
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* grid = new wxFlexGridSizer(2, 2, 8, 8);
        grid->AddGrowableCol(1, 1);

        grid->Add(new wxStaticText(this, wxID_ANY, "Новый пароль:"),
                  0, wxALIGN_CENTER_VERTICAL);
        pass1Ctrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                    wxDefaultPosition, wxDefaultSize,
                                    wxTE_PASSWORD);
        grid->Add(pass1Ctrl_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Повтор:"),
                  0, wxALIGN_CENTER_VERTICAL);
        pass2Ctrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                    wxDefaultPosition, wxDefaultSize,
                                    wxTE_PASSWORD);
        grid->Add(pass2Ctrl_, 1, wxEXPAND);

        v->Add(grid, 1, wxEXPAND | wxALL, 12);
        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
               wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &ChangePasswordDialog::onOk, this, wxID_OK);
        pass1Ctrl_->SetFocus();
        CentreOnParent();
        HelpManager::bindF1(this, "users");
    }

    const wxString& password() const { return password_; }

private:
    void onOk(wxCommandEvent&) {
        password_ = pass1Ctrl_->GetValue();
        wxString confirm = pass2Ctrl_->GetValue();
        if (password_.IsEmpty()) {
            wxMessageBox("Пароль не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            pass1Ctrl_->SetFocus();
            return;
        }
        if (password_ != confirm) {
            wxMessageBox("Пароли не совпадают.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            pass2Ctrl_->SetValue("");
            pass2Ctrl_->SetFocus();
            return;
        }
        EndModal(wxID_OK);
    }

    wxTextCtrl* pass1Ctrl_;
    wxTextCtrl* pass2Ctrl_;
    wxString    password_;
};

} // namespace

// ============================================================
//  UserDialog
// ============================================================
UserDialog::UserDialog(wxWindow* parent, UserRepository& repo,
                       const User& currentUser)
    : wxDialog(parent, wxID_ANY, "Пользователи",
               wxDefaultPosition, wxSize(720, 500),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , currentUser_(currentUser)
{
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.users",
                        wxSize(720, 500), wxSize(560, 360));
    HelpManager::bindF1(this, "users");
}

void UserDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Имя",        wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Админ",      wxLIST_FORMAT_CENTER, 70);
    list_->AppendColumn("Скрыт",      wxLIST_FORMAT_CENTER, 70);
    list_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 320);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_      = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_     = new wxButton(this, wxID_ANY, "Изменить");
    btnPassword_ = new wxButton(this, wxID_ANY, "Сменить пароль");
    btnHide_     = new wxButton(this, wxID_ANY, "Скрыть");
    btnRestore_  = new wxButton(this, wxID_ANY, "Восстановить");
    btnClose_    = new wxButton(this, wxID_CANCEL, "Закрыть");

    h->Add(btnAdd_,      0, wxRIGHT, 6);
    h->Add(btnEdit_,     0, wxRIGHT, 6);
    h->Add(btnPassword_, 0, wxRIGHT, 6);
    h->Add(btnHide_,     0, wxRIGHT, 6);
    h->Add(btnRestore_,  0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,    0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &UserDialog::onAdd,            this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &UserDialog::onEdit,           this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &UserDialog::onChangePassword, this, btnPassword_->GetId());
    Bind(wxEVT_BUTTON, &UserDialog::onHide,           this, btnHide_->GetId());
    Bind(wxEVT_BUTTON, &UserDialog::onRestore,        this, btnRestore_->GetId());
    Bind(wxEVT_BUTTON, &UserDialog::onClose,          this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &UserDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &UserDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &UserDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED, &UserDialog::onItemActivated, this, list_->GetId());

    updateButtons();
}

void UserDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const User& a, const User& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0:
            cmp = a.name.compare(b.name);
            break;
        case 1:
            cmp = (a.is_admin < b.is_admin) ? -1 : (a.is_admin > b.is_admin ? 1 : 0);
            break;
        case 2:
            cmp = (a.hidden < b.hidden) ? -1 : (a.hidden > b.hidden ? 1 : 0);
            break;
        case 3:
            cmp = a.notes.compare(b.notes);
            break;
        default:
            cmp = 0;
            break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void UserDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "Имя", "Админ", "Скрыт", "Примечание" };
    for (int i = 0; i < 4; ++i) {
        wxString title = cols[i];
        if (i == sortColumn_) {
            title += " ";
            title += wxString(wxUniChar(sortAsc_ ? 0x25B2 : 0x25BC));
        }
        wxListItem info;
        info.SetMask(wxLIST_MASK_TEXT);
        info.SetText(title);
        info.SetColumn(i);
        list_->SetColumn(i, info);
    }

    long row = 0;
    for (const auto& u : items_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(u.name));
        list_->SetItem(id, 1, u.is_admin ? "да" : "");
        list_->SetItem(id, 2, u.hidden   ? "да" : "");
        list_->SetItem(id, 3, wxString::FromUTF8(u.notes));
        if (u.hidden) list_->SetItemTextColour(id, wxColour(150, 150, 150));
        ++row;
    }
}

void UserDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить пользователей:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applySort();
    fillList();
    updateButtons();
}

void UserDialog::updateButtons() {
    User* u = selectedUser();
    bool self = (u != nullptr && u->id == currentUser_.id);

    btnEdit_->Enable(u != nullptr);
    btnPassword_->Enable(u != nullptr);
    btnHide_->Enable(u != nullptr && !u->hidden && !self);
    btnRestore_->Enable(u != nullptr && u->hidden);
}

User* UserDialog::selectedUser() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

void UserDialog::onAdd(wxCommandEvent&) {
    User u;
    EditUserDialog dlg(this, u, true, false);
    if (dlg.ShowModal() != wxID_OK) return;

    ChangePasswordDialog pwDlg(this, wxString::FromUTF8(u.name));
    if (pwDlg.ShowModal() != wxID_OK) return;

    u.password = pwDlg.password().utf8_string();
    if (!repo_.insert(u)) {
        wxMessageBox("Не удалось добавить пользователя:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::UserCreated,
        wxString::Format("ID %d '%s', админ: %s",
            u.id, wxString::FromUTF8(u.name.c_str()),
            u.is_admin ? "да" : "нет"));
    reloadList();
}

void UserDialog::onEdit(wxCommandEvent&) {
    User* u = selectedUser();
    if (!u) return;
    User copy = *u;
    bool self = (copy.id == currentUser_.id);
    EditUserDialog dlg(this, copy, false, self);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    wxString ch;
    EventLog::diff("Имя",   u->name,    copy.name,     ch);
    EventLog::diff("Админ", u->is_admin, copy.is_admin, ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::UserUpdated,
            wxString::Format("ID %d '%s': %s", u->id, wxString::FromUTF8(u->name.c_str()), ch));
    reloadList();
}

void UserDialog::onChangePassword(wxCommandEvent&) {
    User* u = selectedUser();
    if (!u) return;
    ChangePasswordDialog dlg(this, wxString::FromUTF8(u->name));
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.setPassword(u->id, dlg.password().utf8_string())) {
        wxMessageBox("Не удалось изменить пароль:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::UserPasswordChanged,
        wxString::Format("Пользователь ID %d '%s'",
            u->id, wxString::FromUTF8(u->name.c_str())));
    wxMessageBox(wxString::Format("Пароль пользователя «%s» изменён.",
                                  wxString::FromUTF8(u->name)),
                 "Готово", wxOK | wxICON_INFORMATION, this);
}

void UserDialog::onHide(wxCommandEvent&) {
    User* u = selectedUser();
    if (!u) return;
    if (u->id == currentUser_.id) {
        wxMessageBox("Нельзя скрыть собственную учётную запись.",
                     "Действие запрещено", wxOK | wxICON_WARNING, this);
        return;
    }
    int answer = wxMessageBox(
        wxString::Format("Скрыть пользователя «%s»?\n\n"
                         "Пользователь не сможет войти в приложение.\n"
                         "Все записи журнала с его участием сохранятся.",
                         wxString::FromUTF8(u->name)),
        "Скрытие пользователя",
        wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (answer != wxYES) return;

    if (!repo_.hide(u->id)) {
        wxMessageBox("Не удалось скрыть пользователя:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::UserHidden,
        wxString::Format("ID %d '%s'", u->id, wxString::FromUTF8(u->name.c_str())));
    reloadList();
}

void UserDialog::onRestore(wxCommandEvent&) {
    User* u = selectedUser();
    if (!u) return;
    User copy = *u;
    copy.hidden = false;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось восстановить пользователя:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::UserRestored,
        wxString::Format("ID %d '%s'", copy.id, wxString::FromUTF8(copy.name.c_str())));
    reloadList();
}

void UserDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void UserDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void UserDialog::onColumnClick(wxListEvent& event) {
    int col = event.GetColumn();
    if (col == sortColumn_) {
        sortAsc_ = !sortAsc_;
    } else {
        sortColumn_ = col;
        sortAsc_ = true;
    }
    applySort();
    fillList();
    updateButtons();
}

void UserDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onEdit(dummy);
}
