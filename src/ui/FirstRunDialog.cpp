#include "ui/FirstRunDialog.h"
#include "ui/AppIcon.xpm"
#include <wx/file.h>
#include <wx/filefn.h>
#include <wx/log.h>

wxString FirstRunDialog::loadReadme(const wxString& path) {
    if (!wxFileExists(path)) return wxString();
    // Нет README — не показываем системное сообщение об ошибке открытия:
    // окно первого запуска само покажет встроенную подсказку.
    wxLogNull noLog;
    wxFile file;
    if (!file.Open(path, wxFile::read)) return wxString();
    wxString text;
    if (!file.ReadAll(&text, wxConvAuto())) return wxString();
    if (!text.empty() && text[0] == wxUniChar(0xFEFF)) text.erase(0, 1);
    text.Replace("\r\n", "\n");
    text.Replace("\r", "\n");
    return text;
}

wxString FirstRunDialog::fallbackText() {
    return wxString(
        "HeatControl управляет электропечами через приборы ОВЕН ТРМ251.\n\n"
        "ПЕРВЫЙ ВХОД\n\n"
        "  Имя пользователя (логин):  admin\n"
        "  Пароль:                    admin\n\n"
        "После входа сразу смените пароль администратора:\n"
        "  «Пользователи» -> «Пользователи» -> «Сменить пароль».\n\n"
        "Файл READ_ME.txt в папке программы не найден.");
}

FirstRunDialog::FirstRunDialog(wxWindow* parent, const wxString& readmeText)
    : wxDialog(parent, wxID_ANY, "HeatControl — первый запуск",
               wxDefaultPosition, wxSize(820, 680),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
    SetIcon(wxIcon(app_xpm));
    wxBoxSizer* root = new wxBoxSizer(wxVERTICAL);

    wxStaticText* title = new wxStaticText(this, wxID_ANY,
                                           "Первый запуск HeatControl");
    wxFont titleFont = title->GetFont();
    titleFont.SetPointSize(titleFont.GetPointSize() + 5);
    titleFont.SetWeight(wxFONTWEIGHT_BOLD);
    title->SetFont(titleFont);
    root->Add(title, 0, wxLEFT | wxRIGHT | wxTOP, 16);

    wxStaticText* login = new wxStaticText(this, wxID_ANY,
        "Для входа: имя пользователя (логин) — admin, пароль — admin");
    wxFont loginFont = login->GetFont();
    loginFont.SetPointSize(loginFont.GetPointSize() + 2);
    loginFont.SetWeight(wxFONTWEIGHT_BOLD);
    login->SetFont(loginFont);
    login->SetForegroundColour(wxColour(0, 70, 130));
    root->Add(login, 0, wxLEFT | wxRIGHT | wxTOP, 16);

    wxStaticText* note = new wxStaticText(this, wxID_ANY,
        "После входа смените пароль администратора: «Пользователи» -> «Пользователи» -> «Сменить пароль».\n"
        "Ниже — памятка READ_ME.txt из папки программы.");
    root->Add(note, 0, wxLEFT | wxRIGHT | wxTOP, 16);

    readmeCtrl_ = new wxTextCtrl(this, wxID_ANY,
        readmeText.empty() ? fallbackText() : readmeText,
        wxDefaultPosition, wxDefaultSize,
        wxTE_MULTILINE | wxTE_READONLY | wxTE_WORDWRAP | wxVSCROLL);
    readmeCtrl_->SetToolTip("Памятка READ_ME.txt из папки программы.");
    root->Add(readmeCtrl_, 1, wxEXPAND | wxALL, 16);

    wxButton* ok = new wxButton(this, wxID_OK, "Продолжить");
    ok->SetDefault();
    wxBoxSizer* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    buttons->Add(ok, 0);
    root->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 16);

    SetSizer(root);
    SetMinSize(wxSize(620, 480));
    SetAffirmativeId(wxID_OK);
    CentreOnScreen();
    readmeCtrl_->SetInsertionPoint(0);
    ok->SetFocus();
}
