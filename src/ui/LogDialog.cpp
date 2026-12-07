#include "ui/LogDialog.h"
#include "services/EventLog.h"
#include <algorithm>

LogDialog::LogDialog(wxWindow* parent)
    : wxDialog(parent, wxID_ANY, "Журнал событий",
               wxDefaultPosition, wxSize(1000, 550),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
{
    createControls();
    reloadList();
    CentreOnParent();
}

void LogDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Время",       wxLIST_FORMAT_LEFT, 140);
    list_->AppendColumn("Печь",        wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Событие",     wxLIST_FORMAT_LEFT, 200);
    list_->AppendColumn("Оператор",    wxLIST_FORMAT_LEFT, 110);
    list_->AppendColumn("Подробности", wxLIST_FORMAT_LEFT, 380);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    wxButton* btnRefresh = new wxButton(this, wxID_ANY, "Обновить");
    wxButton* btnClose   = new wxButton(this, wxID_CANCEL, "Закрыть");

    h->Add(btnRefresh, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose, 0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &LogDialog::onRefresh, this, btnRefresh->GetId());
    Bind(wxEVT_BUTTON, &LogDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_COL_CLICK, &LogDialog::onColumnClick, this, list_->GetId());
}

void LogDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const LogEntry& a, const LogEntry& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: // Время — по id, он монотонно связан с временем
            cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0);
            break;
        case 1: // Печь
            cmp = a.device_name.compare(b.device_name);
            break;
        case 2: // Событие
            cmp = a.event.compare(b.event);
            break;
        case 3: // Оператор
            cmp = a.operator_name.compare(b.operator_name);
            break;
        case 4: // Подробности
            cmp = a.details.compare(b.details);
            break;
        default:
            cmp = 0;
            break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void LogDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "Время", "Печь", "Событие", "Оператор", "Подробности" };
    for (int i = 0; i < 5; ++i) {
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
    for (const auto& e : items_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(e.created_at));
        // Для системных событий (device_id == 0) — пустая ячейка
        list_->SetItem(id, 1, e.device_id > 0
                              ? wxString::FromUTF8(e.device_name)
                              : wxString(""));
        list_->SetItem(id, 2, wxString::FromUTF8(e.event));
        list_->SetItem(id, 3, wxString::FromUTF8(e.operator_name));
        list_->SetItem(id, 4, wxString::FromUTF8(e.details));
        ++row;
    }
}

void LogDialog::reloadList() {
    if (!EventLog::list(500, items_)) {
        wxMessageBox("Не удалось загрузить журнал:\n"
                     + wxString::FromUTF8(EventLog::lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applySort();
    fillList();
}

void LogDialog::onRefresh(wxCommandEvent&) {
    reloadList();
}

void LogDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void LogDialog::onColumnClick(wxListEvent& event) {
    int col = event.GetColumn();
    if (col == sortColumn_) {
        sortAsc_ = !sortAsc_;
    } else {
        sortColumn_ = col;
        // Для времени по умолчанию новые сверху, для остальных — по возрастанию
        sortAsc_ = (col != 0);
    }
    applySort();
    fillList();
}