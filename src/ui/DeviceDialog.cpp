#include "ui/DeviceDialog.h"
#include "services/EventLog.h"
#include <wx/spinctrl.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: редактирование одной печи
// ============================================================
namespace {

class EditDeviceDialog : public wxDialog {
public:
    EditDeviceDialog(wxWindow* parent, Device& d)
        : wxDialog(parent, wxID_ANY,
                   wxString::Format("Редактирование: %s", wxString::FromUTF8(d.name)),
                   wxDefaultPosition, wxSize(460, 380))
        , d_(d)
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* grid = new wxFlexGridSizer(5, 2, 8, 8);
        grid->AddGrowableCol(1, 1);

        // --- Имя ---
        grid->Add(new wxStaticText(this, wxID_ANY, "Имя:"),
                  0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(d_.name));
        nameCtrl_->SetToolTip("Понятное имя печи, отображается на плитке (например, «Малая печь», «Печь №1»).");
        grid->Add(nameCtrl_, 1, wxEXPAND);

        // --- IP ---
        grid->Add(new wxStaticText(this, wxID_ANY, "IP-адрес шлюза:"),
                  0, wxALIGN_CENTER_VERTICAL);
        hostCtrl_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(d_.host));
        hostCtrl_->SetToolTip("IP-адрес Wi-Fi шлюза в сети (например, 192.168.1.100). "
                              "Если поле пустое, печь не подключается.");
        grid->Add(hostCtrl_, 1, wxEXPAND);

        // --- Порт ---
        grid->Add(new wxStaticText(this, wxID_ANY, "TCP-порт:"),
                  0, wxALIGN_CENTER_VERTICAL);
        portCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 1, 65535, d_.port);
        portCtrl_->SetToolTip("Порт Modbus TCP на шлюзе. Обычно 502 (стандарт) или 1502 (если шлюз перенастроен).");
        grid->Add(portCtrl_, 0);

        // --- Адрес прибора ---
        grid->Add(new wxStaticText(this, wxID_ANY, "Адрес прибора (Addr):"),
                  0, wxALIGN_CENTER_VERTICAL);
        addrCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 0, 248, d_.addr);
        addrCtrl_->SetToolTip("Modbus-адрес ТРМ251 на шине RS-485. Обычно 16 (заводской).");
        grid->Add(addrCtrl_, 0);

        // --- Примечание ---
        grid->Add(new wxStaticText(this, wxID_ANY, "Примечание:"),
                  0, wxALIGN_TOP);
        notesCtrl_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(d_.notes),
                                    wxDefaultPosition, wxSize(-1, 80),
                                    wxTE_MULTILINE);
        notesCtrl_->SetToolTip("Свободный текст: модель печи, её расположение, особенности.");
        grid->Add(notesCtrl_, 1, wxEXPAND);

        v->Add(grid, 1, wxEXPAND | wxALL, 12);

        // --- Включено ---
        enableCheck_ = new wxCheckBox(this, wxID_ANY, "Устройство включено (подключаться)");
        enableCheck_->SetToolTip("Включённая печь опрашивается и отображается на плитке. "
                                 "Выключенная - не подключается, плитка не показывается.");
        enableCheck_->SetValue(d_.enable);
        v->Add(enableCheck_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Предупреждение ---
        wxStaticText* warn = new wxStaticText(this, wxID_ANY,
            "Внимание: параметры подключения (IP, порт, адрес) нельзя менять, "
            "пока устройство включено. Сначала снимите галочку «Включено».");
        wxFont f = warn->GetFont();
        f.SetStyle(wxFONTSTYLE_ITALIC);
        warn->SetFont(f);
        warn->SetForegroundColour(wxColour(120, 120, 120));
        v->Add(warn, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
               wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditDeviceDialog::onOk, this, wxID_OK);
        Bind(wxEVT_CHECKBOX, &EditDeviceDialog::onEnableToggle, this);
        
        updateControlsState();
        nameCtrl_->SetFocus();
        CentreOnParent();
    }

private:
    void updateControlsState() {
        bool enable = enableCheck_->GetValue();
        hostCtrl_->Enable(!enable);
        portCtrl_->Enable(!enable);
        addrCtrl_->Enable(!enable);
    }

    void onEnableToggle(wxCommandEvent&) {
        updateControlsState();
    }

    void onOk(wxCommandEvent&) {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Имя не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return;
        }

        bool enable = enableCheck_->GetValue();
        wxString host = hostCtrl_->GetValue().Trim().Trim(false);

        if (enable && host.IsEmpty()) {
            wxMessageBox("Нельзя включить устройство с пустым IP-адресом.",
                         "Ошибка", wxOK | wxICON_WARNING, this);
            hostCtrl_->SetFocus();
            return;
        }

        d_.name   = name.utf8_string();
        d_.host   = host.utf8_string();
        d_.port   = portCtrl_->GetValue();
        d_.addr   = addrCtrl_->GetValue();
        d_.enable = enable;
        d_.notes  = notesCtrl_->GetValue().utf8_string();

        EndModal(wxID_OK);
    }

    Device&     d_;
    wxTextCtrl* nameCtrl_;
    wxTextCtrl* hostCtrl_;
    wxSpinCtrl* portCtrl_;
    wxSpinCtrl* addrCtrl_;
    wxTextCtrl* notesCtrl_;
    wxCheckBox* enableCheck_;
};

} // namespace

// ============================================================
//  DeviceDialog
// ============================================================
DeviceDialog::DeviceDialog(wxWindow* parent, DeviceRepository& repo)
    : wxDialog(parent, wxID_ANY, "Устройства (печи)",
               wxDefaultPosition, wxSize(900, 500),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
{
    createControls();
    reloadList();
}

void DeviceDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("№",          wxLIST_FORMAT_CENTER, 40);
    list_->AppendColumn("Имя",        wxLIST_FORMAT_LEFT, 160);
    list_->AppendColumn("Host",       wxLIST_FORMAT_LEFT, 150);
    list_->AppendColumn("Порт",       wxLIST_FORMAT_RIGHT, 70);
    list_->AppendColumn("Адрес",      wxLIST_FORMAT_RIGHT, 70);
    list_->AppendColumn("Вкл",        wxLIST_FORMAT_CENTER, 60);
    list_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 280);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnEdit_  = new wxButton(this, wxID_ANY, "Изменить");
    btnEdit_->SetToolTip("Открыть форму редактирования выбранной печи. Можно дважды кликнуть по строке.");
    btnClose_ = new wxButton(this, wxID_CANCEL, "Закрыть");

    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,  0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &DeviceDialog::onEdit, this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &DeviceDialog::onClose, this, wxID_CANCEL);
    
    Bind(wxEVT_LIST_ITEM_SELECTED,   &DeviceDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &DeviceDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &DeviceDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &DeviceDialog::onColumnClick,      this, list_->GetId());

    updateButtons();
}

void DeviceDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const Device& a, const Device& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0); break;
        case 1: cmp = a.name.compare(b.name); break;
        case 2: cmp = a.host.compare(b.host); break;
        case 3: cmp = (a.port < b.port) ? -1 : (a.port > b.port ? 1 : 0); break;
        case 4: cmp = (a.addr < b.addr) ? -1 : (a.addr > b.addr ? 1 : 0); break;
        case 5: cmp = (a.enable < b.enable) ? -1 : (a.enable > b.enable ? 1 : 0); break;
        case 6: cmp = a.notes.compare(b.notes); break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void DeviceDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "№", "Имя", "Host", "Порт", "Адрес", "Вкл", "Примечание" };
    for (int i = 0; i < 7; ++i) {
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
    for (const auto& d : items_) {
        long id = list_->InsertItem(row, wxString::Format("%d", d.id));
        list_->SetItem(id, 1, wxString::FromUTF8(d.name));
        list_->SetItem(id, 2, wxString::FromUTF8(d.host));
        list_->SetItem(id, 3, wxString::Format("%d", d.port));
        list_->SetItem(id, 4, wxString::Format("%d", d.addr));
        list_->SetItem(id, 5, d.enable ? "да" : "");
        list_->SetItem(id, 6, wxString::FromUTF8(d.notes));
        
        if (!d.enable) {
            list_->SetItemTextColour(id, wxColour(150, 150, 150));
        }
        ++row;
    }
}

void DeviceDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить устройства:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applySort();
    fillList();
    updateButtons();
}

void DeviceDialog::updateButtons() {
    Device* d = selectedDevice();
    btnEdit_->Enable(d != nullptr);
}

Device* DeviceDialog::selectedDevice() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

void DeviceDialog::onEdit(wxCommandEvent&) {
    Device* d = selectedDevice();
    if (!d) return;
    
    Device copy = *d;
    EditDeviceDialog dlg(this, copy);
    
    if (dlg.ShowModal() != wxID_OK) return;
    
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    wxString ch;
    EventLog::diff("Имя",   d->name,   copy.name,   ch);
    EventLog::diff("Host",  d->host,   copy.host,   ch);
    EventLog::diff("Порт",  d->port,   copy.port,   ch);
    EventLog::diff("Адрес", d->addr,   copy.addr,   ch);
    EventLog::diff("Вкл",   d->enable, copy.enable, ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::DeviceUpdated,
            wxString::Format("ID %d '%s': %s",
                d->id, wxString::FromUTF8(d->name.c_str()), ch),
            d->id);

    reloadList();
}

void DeviceDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void DeviceDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void DeviceDialog::onColumnClick(wxListEvent& event) {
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

void DeviceDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onEdit(dummy);
}