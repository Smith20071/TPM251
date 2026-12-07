#pragma once
#include <wx/wx.h>
#include <wx/string.h>

// ============================================================
//  Менеджер контекстной справки (браузерный вариант).
//
//  Использование в диалоге:
//     HelpManager::bindF1(this);              // в конструкторе
//     someCtrl->SetName("field_xxx");          // у поля
//     someCtrl->SetToolTip("Краткое описание"); // у поля
//
//  При нажатии F1:
//     • HelpManager смотрит на фокусное окно (FindFocus).
//     • Берёт имя контрола (GetName).
//     • Открывает HTML-файл по имени диалога (например, edit_part.html)
//       с якорем на поле (например, edit_part.html#field_xxx).
//     • Если фокус на форме — открывает HTML-файл диалога целиком.
//
//  HTML-файлы хранятся в data/help/ рядом с БД.
//  Открываются в системном браузере.
// ============================================================
class HelpManager {
public:
    // Привязать F1 к форме. Вызывать в конструкторе диалога.
    // contextName — имя HTML-файла (без .html), например "edit_part".
    //               Если пусто — берётся из name формы (form->GetName()).
    static void bindF1(wxWindow* form, const wxString& contextName = "");

    // Открыть справку по контексту (явный вызов, не только по F1).
    // parent — родительское окно (для сообщений об ошибке).
    // context — имя HTML-файла без .html.
    // anchor — якорь внутри файла (например, "field_xxx"), может быть пустым.
    static void showHelp(wxWindow* parent,
                         const wxString& context,
                         const wxString& anchor = "");

private:
    // Путь к папке с HTML-файлами (data/help/).
    static wxString helpDir();
};