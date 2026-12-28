#include "ui/LogDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include "services/EventLog.h"

#include <wx/clipbrd.h>
#include <wx/dataobj.h>

#include <algorithm>
#include <map>
#include <utility>

namespace {

struct ChoiceOption {
    int id;
    wxString label;
};

std::vector<ChoiceOption> sortedOptions(const std::map<int, wxString>& source) {
    std::vector<ChoiceOption> result;
    result.reserve(source.size());
    for (const auto& item : source)
        result.push_back({ item.first, item.second });
    std::sort(result.begin(), result.end(),
              [](const ChoiceOption& a, const ChoiceOption& b) {
                  const int cmp = a.label.CmpNoCase(b.label);
                  return cmp != 0 ? cmp < 0 : a.id < b.id;
              });
    return result;
}

} // namespace

// ============================================================
//  Окно полного текста записи журнала. Открывается двойным кликом:
//  длинные «Подробности» переносятся на несколько строк и прокручиваются.
// ============================================================
namespace {

class EventDetailsDialog : public wxDialog {
public:
    EventDetailsDialog(wxWindow* parent, const LogEntry& e)
        : wxDialog(parent, wxID_ANY, "Запись журнала",
                   wxDefaultPosition, wxSize(760, 520),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* grid = new wxFlexGridSizer(4, 2, 8, 12);
        grid->AddGrowableCol(1, 1);
        auto addRow = [&](const wxString& label, const wxString& value) {
            wxStaticText* l = new wxStaticText(this, wxID_ANY, label);
            wxFont f = l->GetFont();
            f.SetWeight(wxFONTWEIGHT_BOLD);
            l->SetFont(f);
            grid->Add(l, 0, wxALIGN_TOP);
            grid->Add(new wxStaticText(this, wxID_ANY, value), 1, wxEXPAND);
        };
        addRow("Время:", wxString::FromUTF8(e.created_at.c_str()));
        addRow("Устройство:", e.device_id > 0
                            ? wxString::FromUTF8(e.device_name.c_str())
                            : wxString("—"));
        addRow("Событие:", wxString::FromUTF8(e.event_name.c_str()));
        addRow("Оператор:", !e.operator_name.empty()
                                ? wxString::FromUTF8(e.operator_name.c_str())
                                : wxString("Без оператора"));
        v->Add(grid, 0, wxEXPAND | wxALL, 12);

        v->Add(new wxStaticText(this, wxID_ANY,
                 "Подробности (текст можно выделить и скопировать):"),
               0, wxLEFT | wxRIGHT | wxTOP, 12);
        wxString details = wxString::FromUTF8(e.details.c_str());
        if (details.IsEmpty()) details = "(нет подробностей)";
        text_ = new wxTextCtrl(this, wxID_ANY, details,
            wxDefaultPosition, wxDefaultSize,
            wxTE_MULTILINE | wxTE_READONLY | wxTE_BESTWRAP | wxVSCROLL | wxTE_NOHIDESEL);
        text_->SetMinSize(wxSize(560, 280));
        text_->SetBackgroundColour(*wxWHITE);
        v->Add(text_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

        wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
        wxButton* btnCopy = new wxButton(this, wxID_ANY, "Копировать текст");
        wxButton* btnClose = new wxButton(this, wxID_CANCEL, "Закрыть");
        h->Add(btnCopy, 0);
        h->AddStretchSpacer();
        h->Add(btnClose, 0);
        v->Add(h, 0, wxEXPAND | wxALL, 12);
        SetSizer(v);
        SetMinSize(wxSize(560, 380));

        btnCopy->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            if (!wxTheClipboard->Open()) return;
            wxTheClipboard->SetData(new wxTextDataObject(text_->GetValue()));
            wxTheClipboard->Close();
        });
        btnClose->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            EndModal(wxID_CANCEL);
        });
        SetEscapeId(wxID_CANCEL);
        CentreOnParent();
        text_->SetFocus();
        text_->SetInsertionPoint(0);
    }

private:
    wxTextCtrl* text_ = nullptr;
};

} // namespace

LogDialog::LogDialog(wxWindow* parent, int presetDeviceId, bool pidOnly)
    : wxDialog(parent, wxID_ANY, "Журнал событий",
               wxDefaultPosition, wxSize(1120, 620),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
{
    presetDeviceId_ = presetDeviceId;
    presetPidOnly_ = pidOnly;
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.log",
                        wxSize(1120, 620), wxSize(900, 500));
    HelpManager::bindF1(this, "journal");
}

void LogDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Строка фильтров: устройство, событие, оператор, поиск ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Устройство:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    deviceChoice_ = new wxChoice(this, wxID_ANY);
    deviceChoice_->SetMinSize(wxSize(150, -1));
    filterRow->Add(deviceChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Событие:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    eventChoice_ = new wxChoice(this, wxID_ANY);
    eventChoice_->SetMinSize(wxSize(230, -1));
    filterRow->Add(eventChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    pidOnlyCheck_ = new wxCheckBox(this, wxID_ANY, "Только ПИД");
    pidOnlyCheck_->SetToolTip("Показать только события группы «ПИД»: старт теста, "
                              "рекомендация, прерывание, недостаточно данных.");
    pidOnlyCheck_->SetValue(presetPidOnly_);
    filterRow->Add(pidOnlyCheck_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Оператор:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    operatorChoice_ = new wxChoice(this, wxID_ANY);
    operatorChoice_->SetMinSize(wxSize(150, -1));
    filterRow->Add(operatorChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Поиск:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    searchCtrl_ = new wxTextCtrl(this, wxID_ANY);
    searchCtrl_->SetHint("поиск по подстроке");
    searchCtrl_->SetToolTip("Ищет без учёта регистра по времени, печи, событию, "
                            "оператору и подробностям.");
    filterRow->Add(searchCtrl_, 1, wxALIGN_CENTER_VERTICAL);

    v->Add(filterRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    // --- Строка периода: включается галочкой, чтобы по умолчанию
    // показывать весь журнал ---
    wxBoxSizer* periodRow = new wxBoxSizer(wxHORIZONTAL);
    periodCheck_ = new wxCheckBox(this, wxID_ANY, "За период:");
    periodRow->Add(periodCheck_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    periodRow->Add(new wxStaticText(this, wxID_ANY, "С:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    dateFromCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, wxDateTime::Now(),
        wxDefaultPosition, wxSize(110, -1),
        wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    periodRow->Add(dateFromCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    timeFromCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, wxDateTime(0, 0, 0),
        wxDefaultPosition, wxSize(90, -1));
    periodRow->Add(timeFromCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);

    periodRow->Add(new wxStaticText(this, wxID_ANY, "По:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    dateToCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, wxDateTime::Now(),
        wxDefaultPosition, wxSize(110, -1),
        wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    periodRow->Add(dateToCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    timeToCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, wxDateTime(23, 59, 59),
        wxDefaultPosition, wxSize(90, -1));
    periodRow->Add(timeToCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);

    wxButton* btnReset = new wxButton(this, wxID_ANY, "Сбросить фильтры");
    periodRow->Add(btnReset, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(periodRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT);
    list_->SetToolTip("Двойной клик по строке — открыть запись полностью: "
                      "длинные подробности переносятся по строкам и прокручиваются.");
    list_->AppendColumn("Время",       wxLIST_FORMAT_LEFT, 140);
    list_->AppendColumn("Устройство",  wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Событие",     wxLIST_FORMAT_LEFT, 200);
    list_->AppendColumn("Оператор",    wxLIST_FORMAT_LEFT, 110);
    list_->AppendColumn("Подробности", wxLIST_FORMAT_LEFT, 380);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    wxButton* btnRefresh = new wxButton(this, wxID_ANY, "Обновить");
    wxButton* btnCopy = new wxButton(this, wxID_ANY, "Копировать");
    btnCopy->SetToolTip("Скопировать выделенные строки (можно несколько, Ctrl/Cmd-клик) "
                        "в буфер обмена как TSV с заголовком. Ctrl+C. "
                        "Колонки: Время, Устройство, Событие, Оператор, Подробности.");
    wxButton* btnClose   = new wxButton(this, wxID_CANCEL, "Закрыть");
    countLabel_ = new wxStaticText(this, wxID_ANY, "");

    h->Add(btnRefresh, 0, wxRIGHT, 6);
    h->Add(btnCopy, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(countLabel_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
    h->Add(btnClose, 0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    setPeriodEnabled(false);

    Bind(wxEVT_BUTTON, &LogDialog::onRefresh, this, btnRefresh->GetId());
    Bind(wxEVT_BUTTON, &LogDialog::onCopy, this, btnCopy->GetId());
    Bind(wxEVT_BUTTON, &LogDialog::onResetFilters, this, btnReset->GetId());
    Bind(wxEVT_BUTTON, &LogDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_COL_CLICK, &LogDialog::onColumnClick, this, list_->GetId());

    Bind(wxEVT_CHOICE, &LogDialog::onFilterChanged, this, deviceChoice_->GetId());
    Bind(wxEVT_CHOICE, &LogDialog::onFilterChanged, this, eventChoice_->GetId());
    Bind(wxEVT_CHOICE, &LogDialog::onFilterChanged, this, operatorChoice_->GetId());
    Bind(wxEVT_CHECKBOX, &LogDialog::onFilterChanged, this, pidOnlyCheck_->GetId());
    Bind(wxEVT_TEXT,   &LogDialog::onFilterChanged, this, searchCtrl_->GetId());
    Bind(wxEVT_CHECKBOX, &LogDialog::onPeriodToggled, this, periodCheck_->GetId());
    Bind(wxEVT_DATE_CHANGED, &LogDialog::onPeriodChanged, this, dateFromCtrl_->GetId());
    Bind(wxEVT_DATE_CHANGED, &LogDialog::onPeriodChanged, this, dateToCtrl_->GetId());
    Bind(wxEVT_TIME_CHANGED, &LogDialog::onPeriodChanged, this, timeFromCtrl_->GetId());
    Bind(wxEVT_TIME_CHANGED, &LogDialog::onPeriodChanged, this, timeToCtrl_->GetId());

    list_->Bind(wxEVT_KEY_DOWN, &LogDialog::onListKeyDown, this);
    list_->Bind(wxEVT_CONTEXT_MENU, &LogDialog::onListContextMenu, this);
    list_->Bind(wxEVT_LIST_ITEM_ACTIVATED, &LogDialog::onItemActivated, this);
}

int LogDialog::selectedId(wxChoice* choice, const std::vector<int>& ids,
                          int fallback) const {
    if (!choice) return fallback;
    const int sel = choice->GetSelection();
    if (sel < 0 || sel >= static_cast<int>(ids.size())) return fallback;
    return ids[sel];
}

void LogDialog::selectId(wxChoice* choice, const std::vector<int>& ids, int id) {
    if (!choice) return;
    for (size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] == id) {
            choice->SetSelection(static_cast<int>(i));
            return;
        }
    }
    if (!ids.empty()) choice->SetSelection(0);
}

void LogDialog::rebuildChoices() {
    const int prevDevice = firstChoices_ && presetDeviceId_ > 0
                               ? presetDeviceId_
                               : selectedId(deviceChoice_, deviceIds_, -1);
    const int prevEvent = selectedId(eventChoice_, eventIds_, 0);
    const int prevOperator = selectedId(operatorChoice_, operatorIds_, -1);

    std::map<int, wxString> deviceMap;
    std::map<int, wxString> eventMap;
    std::map<int, wxString> operatorMap;

    for (const auto& e : allItems_) {
        if (!deviceMap.count(e.device_id)) {
            wxString label = wxString::FromUTF8(e.device_name);
            if (e.device_id == 0) label = "Пусто";
            else if (label.IsEmpty()) label = wxString::Format("Устройство %d", e.device_id);
            deviceMap[e.device_id] = label;
        }
        if (!eventMap.count(e.event_id)) {
            wxString label = wxString::FromUTF8(e.event_name);
            if (label.IsEmpty()) label = wxString::Format("Событие %d", e.event_id);
            eventMap[e.event_id] = label;
        }
        if (!operatorMap.count(e.operator_id)) {
            wxString label = wxString::FromUTF8(e.operator_name);
            if (e.operator_id == 0) label = "Без оператора";
            else if (label.IsEmpty()) label = wxString::Format("Оператор %d", e.operator_id);
            operatorMap[e.operator_id] = label;
        }
    }
    if (presetDeviceId_ > 0 && !deviceMap.count(presetDeviceId_))
        deviceMap[presetDeviceId_] = wxString::Format("Устройство %d", presetDeviceId_);

    const auto deviceOptions = sortedOptions(deviceMap);
    const auto eventOptions = sortedOptions(eventMap);
    const auto operatorOptions = sortedOptions(operatorMap);

    updatingControls_ = true;

    deviceChoice_->Clear();
    deviceIds_.clear();
    deviceChoice_->Append("Все");
    deviceIds_.push_back(-1);
    for (const auto& o : deviceOptions) {
        deviceChoice_->Append(o.label);
        deviceIds_.push_back(o.id);
    }
    selectId(deviceChoice_, deviceIds_, prevDevice);

    eventChoice_->Clear();
    eventIds_.clear();
    eventChoice_->Append("Все события");
    eventIds_.push_back(0);
    for (const auto& o : eventOptions) {
        eventChoice_->Append(o.label);
        eventIds_.push_back(o.id);
    }
    selectId(eventChoice_, eventIds_, prevEvent);

    operatorChoice_->Clear();
    operatorIds_.clear();
    operatorChoice_->Append("Все операторы");
    operatorIds_.push_back(-1);
    for (const auto& o : operatorOptions) {
        operatorChoice_->Append(o.label);
        operatorIds_.push_back(o.id);
    }
    selectId(operatorChoice_, operatorIds_, prevOperator);

    updatingControls_ = false;
    firstChoices_ = false;
}

void LogDialog::initializePeriod() {
    const wxDateTime now = wxDateTime::Now();
    wxDateTime from = now - wxTimeSpan::Days(7);
    bool found = false;

    for (const auto& e : allItems_) {
        if (e.created_at.size() < 10) continue;
        wxDateTime date;
        if (date.ParseISODate(wxString::FromUTF8(e.created_at.substr(0, 10)))) {
            if (!found || date.IsEarlierThan(from)) {
                from = date;
                found = true;
            }
        }
    }
    from.SetHour(0);
    from.SetMinute(0);
    from.SetSecond(0);
    from.SetMillisecond(0);

    wxDateTime to = now;
    if (to.IsEarlierThan(from)) to = from;

    dateFromCtrl_->SetValue(from);
    timeFromCtrl_->SetValue(from);
    dateToCtrl_->SetValue(to);
    timeToCtrl_->SetValue(to);
    periodInitialized_ = true;
}

void LogDialog::setPeriodEnabled(bool enabled) {
    dateFromCtrl_->Enable(enabled);
    timeFromCtrl_->Enable(enabled);
    dateToCtrl_->Enable(enabled);
    timeToCtrl_->Enable(enabled);
}

LogFilter LogDialog::currentFilter() const {
    LogFilter f;
    f.device_id = selectedId(deviceChoice_, deviceIds_, -1);
    f.event_id = selectedId(eventChoice_, eventIds_, 0);
    f.operator_id = selectedId(operatorChoice_, operatorIds_, -1);
    f.pid_only = pidOnlyCheck_ && pidOnlyCheck_->IsChecked();
    f.search = searchCtrl_->GetValue().Trim().Trim(false);
    f.hasPeriod = periodCheck_->IsChecked();

    if (f.hasPeriod) {
        wxDateTime from = dateFromCtrl_->GetValue();
        wxDateTime tf = timeFromCtrl_->GetValue();
        from.SetHour(tf.GetHour());
        from.SetMinute(tf.GetMinute());
        from.SetSecond(0);
        from.SetMillisecond(0);

        wxDateTime to = dateToCtrl_->GetValue();
        wxDateTime tt = timeToCtrl_->GetValue();
        to.SetHour(tt.GetHour());
        to.SetMinute(tt.GetMinute());
        to.SetSecond(59);
        to.SetMillisecond(0);

        f.from = from.Format("%Y-%m-%d %H:%M:%S");
        f.to = to.Format("%Y-%m-%d %H:%M:%S");
    }
    return f;
}

void LogDialog::copySelectedRows() {
    std::vector<LogEntry> selected;
    long row = -1;
    while ((row = list_->GetNextItem(row, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED)) != -1) {
        if (row >= 0 && row < static_cast<long>(items_.size()))
            selected.push_back(items_[row]);
    }
    if (selected.empty()) {
        wxBell();
        return;
    }
    if (!wxTheClipboard->Open()) return;
    wxTheClipboard->SetData(new wxTextDataObject(buildLogTsv(selected)));
    wxTheClipboard->Close();
}

void LogDialog::selectAllRows() {
    const long n = list_->GetItemCount();
    for (long i = 0; i < n; ++i)
        list_->SetItemState(i, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
}

void LogDialog::onCopy(wxCommandEvent&) {
    copySelectedRows();
}

void LogDialog::onSelectAll(wxCommandEvent&) {
    selectAllRows();
}

void LogDialog::onListKeyDown(wxKeyEvent& event) {
    const int key = event.GetKeyCode();
    if (event.ControlDown() && (key == 'C' || key == 'c')) {
        copySelectedRows();
        return;
    }
    if (event.ControlDown() && (key == 'A' || key == 'a')) {
        selectAllRows();
        return;
    }
    event.Skip();
}

void LogDialog::onListContextMenu(wxContextMenuEvent&) {
    wxMenu menu;
    wxMenuItem* openItem = menu.Append(wxID_OPEN, "Открыть запись");
    wxMenuItem* allItem0 = menu.AppendSeparator();
    (void)allItem0;
    wxMenuItem* copyItem = menu.Append(wxID_COPY, "Копировать выделенные строки\tCtrl+C");
    wxMenuItem* allItem = menu.Append(wxID_SELECTALL, "Выбрать всё\tCtrl+A");
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        long row = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
        if (row < 0)
            row = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_FOCUSED);
        if (row >= 0) showEntryDetails(static_cast<int>(row));
    }, openItem->GetId());
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { copySelectedRows(); }, copyItem->GetId());
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { selectAllRows(); }, allItem->GetId());
    list_->PopupMenu(&menu, list_->ScreenToClient(wxGetMousePosition()));
}

void LogDialog::onItemActivated(wxListEvent& event) {
    showEntryDetails(static_cast<int>(event.GetIndex()));
}

void LogDialog::showEntryDetails(int row) {
    if (row < 0 || row >= static_cast<int>(items_.size())) return;
    EventDetailsDialog dlg(this, items_[row]);
    dlg.ShowModal();
}

void LogDialog::applyFilters() {
    const LogFilter filter = currentFilter();
    const bool badPeriod = filter.hasPeriod && filter.from > filter.to;

    items_.clear();
    if (!badPeriod) {
        for (const auto& e : allItems_) {
            if (matchesLogFilter(e, filter)) items_.push_back(e);
        }
    }
    applySort();
    fillList();

    if (badPeriod)
        countLabel_->SetLabel("Период: начало позже конца");
    else
        countLabel_->SetLabel(wxString::Format("Показано: %d из %d",
                                               static_cast<int>(items_.size()),
                                               static_cast<int>(allItems_.size())));
}

void LogDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const LogEntry& a, const LogEntry& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: // Время — по id, он монотонно связан с временем
            cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0);
            break;
        case 1: // Устройство
            cmp = a.device_name.compare(b.device_name);
            break;
        case 2: // Событие
            cmp = a.event_name.compare(b.event_name);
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

    wxString cols[] = { "Время", "Устройство", "Событие", "Оператор", "Подробности" };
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
        list_->SetItem(id, 1, e.device_id > 0
                              ? wxString::FromUTF8(e.device_name)
                              : wxString(""));
        list_->SetItem(id, 2, wxString::FromUTF8(e.event_name));
        list_->SetItem(id, 3, wxString::FromUTF8(e.operator_name));
        list_->SetItem(id, 4, wxString::FromUTF8(e.details));
        ++row;
    }
}

void LogDialog::reloadList() {
    std::vector<LogEntry> fresh;
    if (!EventLog::listAll(fresh)) {
        wxMessageBox("Не удалось загрузить журнал:\n"
                     + wxString::FromUTF8(EventLog::lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        fresh.clear();
    }
    allItems_ = std::move(fresh);

    if (!periodInitialized_) initializePeriod();
    rebuildChoices();
    applyFilters();
}

void LogDialog::onRefresh(wxCommandEvent&) {
    reloadList();
}

void LogDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void LogDialog::onFilterChanged(wxCommandEvent&) {
    if (updatingControls_) return;
    applyFilters();
}

void LogDialog::onPeriodChanged(wxDateEvent&) {
    if (updatingControls_) return;
    applyFilters();
}

void LogDialog::onPeriodToggled(wxCommandEvent&) {
    if (updatingControls_) return;
    setPeriodEnabled(periodCheck_->IsChecked());
    applyFilters();
}

void LogDialog::onResetFilters(wxCommandEvent&) {
    updatingControls_ = true;
    if (!deviceIds_.empty()) deviceChoice_->SetSelection(0);
    if (!eventIds_.empty()) eventChoice_->SetSelection(0);
    if (!operatorIds_.empty()) operatorChoice_->SetSelection(0);
    searchCtrl_->Clear();
    pidOnlyCheck_->SetValue(false);
    periodCheck_->SetValue(false);
    setPeriodEnabled(false);
    initializePeriod();
    updatingControls_ = false;
    applyFilters();
}

void LogDialog::onColumnClick(wxListEvent& event) {
    int col = event.GetColumn();
    if (col == sortColumn_) {
        sortAsc_ = !sortAsc_;
    } else {
        sortColumn_ = col;
        sortAsc_ = (col != 0);
    }
    applySort();
    fillList();
}
