#pragma once
#include <wx/wx.h>
#include <wx/html/htmlwin.h>
#include <vector>

// ============================================================
//  Окна для ссылок в примечаниях:
//    NoteLinkDialog — «Вставить ссылку» (адрес + название);
//    NoteViewDialog — просмотр примечания, ссылки кликабельны.
// ============================================================

class NoteLinkDialog : public wxDialog {
public:
    explicit NoteLinkDialog(wxWindow* parent);

    wxString address() const;
    wxString title() const;

private:
    void onOk(wxCommandEvent&);

    wxTextCtrl* addressCtrl_ = nullptr;
    wxTextCtrl* titleCtrl_   = nullptr;
};

class NoteViewDialog : public wxDialog {
public:
    NoteViewDialog(wxWindow* parent, const wxString& title, const wxString& text);

private:
    void onLinkClicked(wxHtmlLinkEvent& event);
    void onCopy(wxCommandEvent&);

    wxString              text_;
    std::vector<wxString> addresses_;
    wxHtmlWindow*         html_ = nullptr;
};

// Небольшое окно предпросмотра для карточек: текст с кликабельными
// ссылками, обновляется по мере набора. Ошибки открытия не показывает —
// это предпросмотр, а не полноценный просмотр.
class NotePreview : public wxHtmlWindow {
public:
    explicit NotePreview(wxWindow* parent);

    void setNote(const wxString& text);
    wxString note() const { return note_; }

private:
    void onLinkClicked(wxHtmlLinkEvent& event);

    wxString              note_;
    std::vector<wxString> addresses_;
};

// ============================================================
//  Поле примечания в карточке.
//
//  Обычно показывает готовый текст: разметка ссылок превращена в подписи,
//  клик по подписи открывает адрес. Примечание правят редко (при заведении
//  карточки), поэтому кнопок в обычном режиме нет — двойной клик по полю
//  включает правку, и только тогда появляются «Вставить ссылку…»,
//  «Сохранить» и «Отмена».
//
//  В базу поле ничего не пишет: «Сохранить» возвращает текст в карточку,
//  а запись в базу делает ОК карточки.
// ============================================================
class NotesField : public wxPanel {
public:
    explicit NotesField(wxWindow* parent, const wxSize& size = wxDefaultSize);

    void     setNote(const wxString& text);
    wxString note() const;
    bool     isEditing() const { return editing_; }

    void beginEdit();
    // Только просмотр (оператор без прав на правку справочника)
    void setReadOnly(bool readOnly);

private:
    void endEdit(bool save);
    void onDoubleClick(wxMouseEvent& event);
    void onSave(wxCommandEvent& event);
    void onCancel(wxCommandEvent& event);
    void onInsertLink(wxCommandEvent& event);
    void onEditKey(wxKeyEvent& event);

    wxBoxSizer*  sizer_ = nullptr;
    NotePreview* preview_ = nullptr;
    wxPanel*     editPanel_ = nullptr;
    wxTextCtrl*  edit_ = nullptr;
    wxButton*    btnLink_ = nullptr;
    wxButton*    btnSave_ = nullptr;
    wxButton*    btnCancel_ = nullptr;

    wxString note_;
    bool     editing_ = false;
    bool     readOnly_ = false;
};
