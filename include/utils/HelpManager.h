#pragma once
#include <wx/wx.h>
#include <wx/string.h>

// ============================================================
//  Менеджер контекстной справки (браузерный вариант).
//
//  Использование в форме или диалоге:
//     HelpManager::bindF1(this, "recipes");    // в конструкторе; имя HTML без .html
//     someCtrl->SetName("field_xxx");          // у поля, если есть якорь в странице
//     someCtrl->SetToolTip("Краткое описание"); // у поля
//
//  При нажатии F1:
//     • Форма получает wxEVT_CHAR_HOOK и определяет контекст — имя страницы,
//       переданное в bindF1 (например, "recipes").
//     • Если фокус на поле с явным именем field_xxx, к адресу добавляется
//       якорь этой страницы (например, dictionaries/materials.html#field_name).
//     • Иначе открывается страница целиком.
//
//  HTML-файлы хранятся в data/help/ рядом с БД.
//  Открываются в системном браузере.
// ============================================================
class HelpManager {
public:
    // Привязать F1 к форме. Вызывать в конструкторе диалога.
    // contextName — имя HTML-страницы (без .html), например "recipes"
    //               или "dictionaries/materials". Если пусто — берётся
    //               из name формы (form->GetName()).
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
