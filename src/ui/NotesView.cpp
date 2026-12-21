#include "ui/NotesView.h"
#include "utils/NotesMarkup.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/clipbrd.h>

// ============================================================
//  Вставка ссылки: адрес и название
// ============================================================
NoteLinkDialog::NoteLinkDialog(wxWindow* parent)
    : wxDialog(parent, wxID_ANY, "Вставить ссылку",
               wxDefaultPosition, wxSize(520, 260),
               wxDEFAULT_DIALOG_STYLE)
{
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxFlexGridSizer* grid = new wxFlexGridSizer(2, 2, 8, 8);
    grid->AddGrowableCol(1, 1);

    grid->Add(new wxStaticText(this, wxID_ANY, "Адрес:"), 0, wxALIGN_CENTER_VERTICAL);
    addressCtrl_ = new wxTextCtrl(this, wxID_ANY);
    addressCtrl_->SetToolTip(
        "Ссылка в интернете, файл, папка или программа.\n"
        "Например: https://example.com, \\\\сервер\\чертежи\\деталь.pdf, "
        "C:\\Windows\\System32\\calc.exe, calc.exe");
    grid->Add(addressCtrl_, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, "Название:"), 0, wxALIGN_CENTER_VERTICAL);
    titleCtrl_ = new wxTextCtrl(this, wxID_ANY);
    titleCtrl_->SetToolTip(
        "Что увидит оператор вместо адреса.\n"
        "Можно не заполнять — тогда будет виден сам адрес.");
    grid->Add(titleCtrl_, 1, wxEXPAND);

    v->Add(grid, 0, wxEXPAND | wxALL, 12);

    wxStaticText* hint = new wxStaticText(this, wxID_ANY,
        "В текст попадёт: [Название](адрес). При просмотре видно название, "
        "клик открывает адрес.");
    hint->SetForegroundColour(wxColour(110, 110, 110));
    v->Add(hint, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 10);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &NoteLinkDialog::onOk, this, wxID_OK);

    // Если оператор уже скопировал ссылку — подставляем её в «Адрес»
    if (wxTheClipboard->Open()) {
        if (wxTheClipboard->IsSupported(wxDF_TEXT)) {
            wxTextDataObject data;
            wxTheClipboard->GetData(data);
            wxString clip = data.GetText();
            clip.Trim().Trim(false);
            if (NotesMarkup::looksLikeAddress(clip))
                addressCtrl_->SetValue(clip);
        }
        wxTheClipboard->Close();
    }

    addressCtrl_->SetFocus();
    CentreOnParent();
    HelpManager::bindF1(this, "notes");
}

wxString NoteLinkDialog::address() const {
    return addressCtrl_ ? addressCtrl_->GetValue() : wxString();
}

wxString NoteLinkDialog::title() const {
    return titleCtrl_ ? titleCtrl_->GetValue() : wxString();
}

void NoteLinkDialog::onOk(wxCommandEvent&) {
    const wxString addr = addressCtrl_->GetValue().Trim().Trim(false);
    if (addr.IsEmpty()) {
        wxMessageBox("Введите адрес ссылки.", "Ссылка",
                     wxOK | wxICON_WARNING, this);
        addressCtrl_->SetFocus();
        return;
    }
    addressCtrl_->SetValue(addr);

    const wxString title = titleCtrl_->GetValue().Trim().Trim(false);
    titleCtrl_->SetValue(title);

    EndModal(wxID_OK);
}

// ============================================================
//  Просмотр примечания: ссылки кликабельны
// ============================================================
NoteViewDialog::NoteViewDialog(wxWindow* parent,
                               const wxString& title,
                               const wxString& text)
    : wxDialog(parent, wxID_ANY, title,
               wxDefaultPosition, wxSize(680, 460),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , text_(text)
{
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    html_ = new wxHtmlWindow(this, wxID_ANY, wxDefaultPosition,
                             wxDefaultSize, wxHW_SCROLLBAR_AUTO);
    html_->SetBackgroundColour(*wxWHITE);

    wxString page = "<html><body bgcolor=\"#FFFFFF\">"
                    "<font face=\"Segoe UI\" size=\"2\">";
    page += NotesMarkup::toHtml(text_, addresses_);
    page += "</font></body></html>";
    html_->SetPage(page);

    v->Add(html_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);

    if (!addresses_.empty()) {
        wxStaticText* hint = new wxStaticText(this, wxID_ANY,
            wxString::Format("Ссылок: %d — нажмите на название, чтобы открыть.",
                             static_cast<int>(addresses_.size())));
        hint->SetForegroundColour(wxColour(110, 110, 110));
        h->Add(hint, 0, wxALIGN_CENTER_VERTICAL);
    }

    h->AddStretchSpacer();

    wxButton* btnCopy = new wxButton(this, wxID_ANY, "Копировать текст");
    btnCopy->SetToolTip("Скопировать примечание как текст, вместе с разметкой ссылок.");
    wxButton* btnClose = new wxButton(this, wxID_CANCEL, "Закрыть");
    h->Add(btnCopy,  0, wxRIGHT, 6);
    h->Add(btnClose, 0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    html_->Bind(wxEVT_HTML_LINK_CLICKED, &NoteViewDialog::onLinkClicked, this);
    Bind(wxEVT_BUTTON, &NoteViewDialog::onCopy, this, btnCopy->GetId());
    Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); }, wxID_CANCEL);

    WindowState::attach(this, "dlg.note_view",
                        wxSize(680, 460), wxSize(480, 320));
    HelpManager::bindF1(this, "notes");
}

void NoteViewDialog::onLinkClicked(wxHtmlLinkEvent& event) {
    const wxString href = event.GetLinkInfo().GetHref();

    if (href.StartsWith("hc:")) {
        long index = -1;
        if (href.Mid(3).ToLong(&index) && index >= 0 &&
            index < static_cast<long>(addresses_.size())) {
            if (!NotesMarkup::openAddress(addresses_[index])) {
                wxMessageBox("Не удалось открыть:\n" + addresses_[index],
                             "Ссылка", wxOK | wxICON_WARNING, this);
            }
        }
        return;   // сами решаем, куда открывать: wxHtmlWindow не вмешивается
    }

    event.Skip();
}

void NoteViewDialog::onCopy(wxCommandEvent&) {
    if (wxTheClipboard->Open()) {
        wxTheClipboard->SetData(new wxTextDataObject(text_));
        wxTheClipboard->Close();
    }
}

// ============================================================
//  Предпросмотр примечания в карточке
// ============================================================
NotePreview::NotePreview(wxWindow* parent)
    : wxHtmlWindow(parent, wxID_ANY, wxDefaultPosition, wxSize(-1, 120),
                   wxHW_SCROLLBAR_AUTO | wxBORDER_SIMPLE)
{
    SetBackgroundColour(*wxWHITE);
    SetToolTip("Так примечание увидит оператор: подпись вместо разметки, "
               "клик открывает ссылку.\n"
               "Двойной клик — редактировать примечание.");
    Bind(wxEVT_HTML_LINK_CLICKED, &NotePreview::onLinkClicked, this);
}

void NotePreview::setNote(const wxString& text) {
    note_ = text;
    addresses_.clear();

    wxString plain = text;
    plain.Trim().Trim(false);

    wxString page = "<html><body bgcolor=\"#FFFFFF\">"
                    "<font face=\"Segoe UI\" size=\"2\">";
    if (plain.IsEmpty()) {
        page += "<font color=\"#909090\">Примечание пустое. "
                "Двойной клик — добавить.</font>";
    } else {
        page += NotesMarkup::toHtml(text, addresses_);
    }
    page += "</font></body></html>";
    SetPage(page);
}

void NotePreview::onLinkClicked(wxHtmlLinkEvent& event) {
    const wxString href = event.GetLinkInfo().GetHref();

    if (href.StartsWith("hc:")) {
        long index = -1;
        if (href.Mid(3).ToLong(&index) && index >= 0 &&
            index < static_cast<long>(addresses_.size())) {
            NotesMarkup::openAddress(addresses_[index]);
        }
        return;
    }

    event.Skip();
}

// ============================================================
//  Поле примечания: просмотр по умолчанию, правка по двойному клику
// ============================================================
NotesField::NotesField(wxWindow* parent, const wxSize& size)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, size)
{
    sizer_ = new wxBoxSizer(wxVERTICAL);

    // --- Режим просмотра ---
    preview_ = new NotePreview(this);
    preview_->SetMinSize(wxSize(-1, 120));
    sizer_->Add(preview_, 1, wxEXPAND);

    // --- Режим правки: поле и кнопки, видны только в правке ---
    editPanel_ = new wxPanel(this);
    wxBoxSizer* ev = new wxBoxSizer(wxVERTICAL);

    edit_ = new wxTextCtrl(editPanel_, wxID_ANY, "", wxDefaultPosition,
                           wxSize(-1, 90), wxTE_MULTILINE);
    edit_->SetToolTip(
        "Текст примечания. Ссылка записывается как [Название](адрес)\n"
        "или вставляется кнопкой «Вставить ссылку...».");
    ev->Add(edit_, 1, wxEXPAND);

    wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);

    btnLink_ = new wxButton(editPanel_, wxID_ANY, "Вставить ссылку...");
    btnLink_->SetToolTip(
        "Вставить в примечание ссылку: [Название](адрес).\n"
        "Адрес — веб-ссылка, файл, папка или программа.");
    row->Add(btnLink_, 0, wxRIGHT, 6);
    row->AddStretchSpacer();

    btnSave_ = new wxButton(editPanel_, wxID_ANY, "Сохранить");
    btnSave_->SetToolTip("Вернуть текст в карточку. В базу запись уйдёт по кнопке ОК.");
    row->Add(btnSave_, 0, wxRIGHT, 6);

    btnCancel_ = new wxButton(editPanel_, wxID_ANY, "Отмена");
    btnCancel_->SetToolTip("Вернуть прежний текст примечания.");
    row->Add(btnCancel_, 0);

    ev->Add(row, 0, wxEXPAND | wxTOP, 4);
    editPanel_->SetSizer(ev);
    editPanel_->Hide();

    sizer_->Add(editPanel_, 1, wxEXPAND);
    SetSizer(sizer_);

    preview_->Bind(wxEVT_LEFT_DCLICK, &NotesField::onDoubleClick, this);
    edit_->Bind(wxEVT_CHAR_HOOK,     &NotesField::onEditKey,    this);
    Bind(wxEVT_BUTTON, &NotesField::onSave,       this, btnSave_->GetId());
    Bind(wxEVT_BUTTON, &NotesField::onCancel,     this, btnCancel_->GetId());
    Bind(wxEVT_BUTTON, &NotesField::onInsertLink, this, btnLink_->GetId());
}

void NotesField::setNote(const wxString& text) {
    note_ = text;
    editing_ = false;
    editPanel_->Hide();
    preview_->Show();
    preview_->setNote(note_);
    Layout();
}

wxString NotesField::note() const {
    if (editing_ && edit_) return edit_->GetValue();
    return note_;
}

void NotesField::beginEdit() {
    if (editing_ || readOnly_) return;

    editing_ = true;
    edit_->SetValue(note_);
    preview_->Hide();
    editPanel_->Show();
    Layout();
    edit_->SetFocus();
    edit_->SetInsertionPointEnd();
}

void NotesField::setReadOnly(bool readOnly) {
    readOnly_ = readOnly;
    if (readOnly && editing_)
        endEdit(false);

    preview_->SetToolTip(
        readOnly
            ? "Примечание можно только прочитать: клик по подписи открывает ссылку."
            : "Так примечание увидит оператор: подпись вместо разметки, "
              "клик открывает ссылку.\nДвойной клик — редактировать примечание.");
}

void NotesField::endEdit(bool save) {
    if (!editing_) return;

    if (save) {
        note_ = edit_->GetValue();
        preview_->setNote(note_);
    }

    editing_ = false;
    editPanel_->Hide();
    preview_->Show();
    Layout();
}

void NotesField::onDoubleClick(wxMouseEvent&) {
    beginEdit();
}

void NotesField::onSave(wxCommandEvent&) {
    endEdit(true);
}

void NotesField::onCancel(wxCommandEvent&) {
    endEdit(false);
}

void NotesField::onInsertLink(wxCommandEvent&) {
    NoteLinkDialog dlg(this);
    if (dlg.ShowModal() != wxID_OK) return;
    NotesMarkup::insertAtCaret(edit_, dlg.title(), dlg.address());
}

void NotesField::onEditKey(wxKeyEvent& event) {
    // Esc — отменить правку, Ctrl+Enter — сохранить
    if (event.GetKeyCode() == WXK_ESCAPE) {
        endEdit(false);
        return;
    }
    if (event.GetKeyCode() == WXK_RETURN && event.ControlDown()) {
        endEdit(true);
        return;
    }
    event.Skip();
}
