#include "ui/SelectRunDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include "data/Database.h"
#include <sqlite3.h>
#include <wx/statline.h>

SelectRunDialog::SelectRunDialog(wxWindow* parent,
                                 Database& db,
                                 int deviceId,
                                 int historyDepthDays)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("Запуски рецептов (печь %d)", deviceId),
               wxDefaultPosition, wxSize(900, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , db_(db)
    , deviceId_(deviceId)
    , historyDepthDays_(historyDepthDays > 0 ? historyDepthDays : 30)
{
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.select_run",
                        wxSize(900, 600), wxSize(700, 420));
    HelpManager::bindF1(this, "telemetry");
}

void SelectRunDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Диапазон «С» / «По» ---
    wxFlexGridSizer* range = new wxFlexGridSizer(2, 4, 6, 6);
    range->AddGrowableCol(1, 1);
    range->AddGrowableCol(3, 1);

    range->Add(new wxStaticText(this, wxID_ANY, "С:"),
               0, wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* fromRow = new wxBoxSizer(wxHORIZONTAL);
    dateFromCtrl_ = new wxDatePickerCtrl(this, wxID_ANY,
        wxDateTime::Now() - wxDateSpan::Days(historyDepthDays_ - 1),
        wxDefaultPosition, wxDefaultSize,
        wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    timeFromCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, wxDateTime(0, 0, 0));
    fromRow->Add(dateFromCtrl_, 1, wxEXPAND | wxRIGHT, 4);
    fromRow->Add(timeFromCtrl_, 0);
    range->Add(fromRow, 1, wxEXPAND);

    range->Add(new wxStaticText(this, wxID_ANY, "По:"),
               0, wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* toRow = new wxBoxSizer(wxHORIZONTAL);
    dateToCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, wxDateTime::Now(),
        wxDefaultPosition, wxDefaultSize,
        wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    timeToCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, wxDateTime(23, 59, 59));
    toRow->Add(dateToCtrl_, 1, wxEXPAND | wxRIGHT, 4);
    toRow->Add(timeToCtrl_, 0);
    range->Add(toRow, 1, wxEXPAND);

    v->Add(range, 0, wxEXPAND | wxALL, 10);

    // --- Кнопка «Применить» ---
    wxBoxSizer* applyRow = new wxBoxSizer(wxHORIZONTAL);
    applyRow->AddStretchSpacer();
    btnApply_ = new wxButton(this, wxID_ANY, "Применить");
    btnApply_->SetToolTip("Перечитать список запусков по новому диапазону дат.");
    applyRow->Add(btnApply_, 0);
    v->Add(applyRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    // --- Список ---
    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Дата/время", wxLIST_FORMAT_LEFT, 160);
    list_->AppendColumn("Событие",    wxLIST_FORMAT_LEFT, 700);

    v->Add(list_, 1, wxEXPAND | wxLEFT | wxRIGHT, 10);

    // --- Кнопки ---
    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnOk_     = new wxButton(this, wxID_OK, "Выбрать");
    btnCancel_ = new wxButton(this, wxID_CANCEL, "Отмена");
    h->AddStretchSpacer();
    h->Add(btnOk_,     0, wxRIGHT, 6);
    h->Add(btnCancel_, 0);

    v->Add(h, 0, wxEXPAND | wxALL, 10);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &SelectRunDialog::onApply,  this, btnApply_->GetId());
    Bind(wxEVT_BUTTON, &SelectRunDialog::onOk,     this, wxID_OK);
    Bind(wxEVT_BUTTON, &SelectRunDialog::onCancel, this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &SelectRunDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &SelectRunDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &SelectRunDialog::onItemActivated,    this, list_->GetId());

    btnOk_->Enable(false);
}

void SelectRunDialog::reloadList() {
    runs_.clear();
    list_->DeleteAllItems();

    // Собираем «С» и «По» из полей
    wxDateTime from = dateFromCtrl_->GetValue();
    from.SetHour(timeFromCtrl_->GetValue().GetHour());
    from.SetMinute(timeFromCtrl_->GetValue().GetMinute());
    from.SetSecond(timeFromCtrl_->GetValue().GetSecond());

    wxDateTime to = dateToCtrl_->GetValue();
    to.SetHour(timeToCtrl_->GetValue().GetHour());
    to.SetMinute(timeToCtrl_->GetValue().GetMinute());
    to.SetSecond(timeToCtrl_->GetValue().GetSecond());

    std::string fromStr = from.Format("%Y-%m-%d %H:%M:%S").ToStdString();
    std::string toStr   = to.Format("%Y-%m-%d %H:%M:%S").ToStdString();

    // Запрос к log: event_id = 42 (ProgramStarted), device_id = N
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT created_at, details FROM log "
        "WHERE device_id = ? AND event_id = 42 "
        "  AND created_at BETWEEN ? AND ? "
        "ORDER BY created_at ASC";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        wxMessageBox("Ошибка запроса к журналу: " +
                     wxString::FromUTF8(sqlite3_errmsg(db_.handle())),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    sqlite3_bind_int (stmt, 1, deviceId_);
    sqlite3_bind_text(stmt, 2, fromStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, toStr.c_str(), -1, SQLITE_TRANSIENT);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        RunEntry e;
        const unsigned char* t = sqlite3_column_text(stmt, 0);
        wxDateTime dt;
        if (t) {
            dt.ParseFormat(wxString::FromUTF8(reinterpret_cast<const char*>(t)),
                           "%Y-%m-%d %H:%M:%S");
        }
        e.time = dt;

        const unsigned char* d = sqlite3_column_text(stmt, 1);
        e.details = d ? reinterpret_cast<const char*>(d) : "";

        runs_.push_back(e);
    }
    sqlite3_finalize(stmt);

    // Заполняем список
    long row = 0;
    for (const auto& r : runs_) {
        long id = list_->InsertItem(row,
            r.time.IsValid() ? r.time.Format("%d.%m.%Y %H:%M:%S") : "—");
        list_->SetItem(id, 1, wxString::FromUTF8(r.details));
        ++row;
    }

    if (runs_.empty()) {
        // Показать сообщение «за выбранный период запусков нет»
        btnOk_->Enable(false);
    }
}

void SelectRunDialog::fillRangeFromSelection() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= runs_.size()) return;

    selectedFrom_ = runs_[sel].time;

    // «По» = время следующего запуска, или now
    if (sel + 1 < static_cast<long>(runs_.size())) {
        selectedTo_ = runs_[sel + 1].time;
    } else {
        selectedTo_ = wxDateTime::Now();
    }

    btnOk_->Enable(true);
}

void SelectRunDialog::onApply(wxCommandEvent&) {
    reloadList();
    btnOk_->Enable(false);
    selectedFrom_ = wxDateTime();
    selectedTo_   = wxDateTime();
}

void SelectRunDialog::onOk(wxCommandEvent&) {
    if (!selectedFrom_.IsValid()) {
        // Если ничего не выбрано — берём первую строку (если есть)
        if (!runs_.empty()) {
            selectedFrom_ = runs_[0].time;
            selectedTo_   = (runs_.size() > 1) ? runs_[1].time : wxDateTime::Now();
        } else {
            wxMessageBox("Нет запусков за выбранный период.",
                         "Выбор запуска", wxOK | wxICON_INFORMATION, this);
            return;
        }
    }
    EndModal(wxID_OK);
}

void SelectRunDialog::onCancel(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void SelectRunDialog::onSelectionChanged(wxListEvent&) {
    fillRangeFromSelection();
}

void SelectRunDialog::onItemActivated(wxListEvent&) {
    fillRangeFromSelection();
    wxCommandEvent dummy;
    onOk(dummy);
}
