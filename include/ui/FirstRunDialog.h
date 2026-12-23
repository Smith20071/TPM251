#pragma once
#include <wx/wx.h>

// Окно первого запуска: показывает READ_ME.txt из папки программы
// и явно называет логин и пароль, созданные для новой базы.
class FirstRunDialog : public wxDialog {
public:
    FirstRunDialog(wxWindow* parent, const wxString& readmeText);

    // Прочитать README (UTF-8 с BOM или без). Пустая строка — файл не прочитан.
    static wxString loadReadme(const wxString& path);

    // Текст на случай, если READ_ME.txt рядом с программой не найден.
    static wxString fallbackText();

private:
    wxTextCtrl* readmeCtrl_ = nullptr;
};
