#include "ui/ConnectionDialog.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <wx/msw/registry.h>

namespace {

// --- Доступные COM-порты из реестра (HARDWARE\DEVICEMAP\SERIALCOMM) ---
std::vector<wxString> listComPorts() {
    std::vector<wxString> ports;
    wxRegKey key(wxRegKey::HKLM, "HARDWARE\\DEVICEMAP\\SERIALCOMM");
    if (!key.Exists() || !key.Open(wxRegKey::Read)) return ports;

    wxString valueName;
    long index = 0;
    if (!key.GetFirstValue(valueName, index)) return ports;

    do {
        wxString value;
        if (key.QueryValue(valueName, value)) {
            value.Trim().Trim(false);
            if (!value.IsEmpty()) ports.push_back(value);
        }
    } while (key.GetNextValue(valueName, index));

    return ports;
}

wxString parityText(int p) {
    switch (p) {
    case 1: return "чётность";
    case 2: return "нечётность";
    default: return "нет";
    }
}

// ============================================================
//  Вспомогательный диалог: один интерфейс связи
// ============================================================
class EditConnectionDialog : public wxDialog {
public:
    EditConnectionDialog(wxWindow* parent, Connection& c, bool isNew)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый интерфейс связи" : "Интерфейс связи",
                   wxDefaultPosition, wxSize(560, 600),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
        , c_(c)
    {
        createControls();
        fillFrom(c_);
        updateTypePanels();
        WindowState::attach(this, "dlg.edit_connection",
                            wxSize(560, 600), wxSize(520, 520));
        HelpManager::bindF1(this, "connections");
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* top = new wxFlexGridSizer(2, 2, 8, 8);
        top->AddGrowableCol(1, 1);

        top->Add(new wxStaticText(this, wxID_ANY, "Название:"),
                 0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY);
        nameCtrl_->SetToolTip("Как называть интерфейс: «Шлюз цеха», «Линия RS485-1». "
                              "Одно и то же имя будет в списке устройств.");
        top->Add(nameCtrl_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Тип:"),
                 0, wxALIGN_CENTER_VERTICAL);
        typeChoice_ = new wxChoice(this, wxID_ANY);
        typeChoice_->Append("TCP (шлюз в сети)");
        typeChoice_->Append("RTU (COM-порт, RS485)");
        typeChoice_->SetToolTip("TCP — печь (или шлюз) по сети. "
                                "RTU — приборы на линии RS485 через USB-переходник.");
        top->Add(typeChoice_, 0);

        v->Add(top, 0, wxEXPAND | wxALL, 12);

        // --- Параметры TCP ---
        tcpPanel_ = new wxPanel(this);
        wxFlexGridSizer* tcpGrid = new wxFlexGridSizer(2, 2, 8, 8);
        tcpGrid->AddGrowableCol(1, 1);

        tcpGrid->Add(new wxStaticText(tcpPanel_, wxID_ANY, "Адрес (host):"),
                     0, wxALIGN_CENTER_VERTICAL);
        hostCtrl_ = new wxTextCtrl(tcpPanel_, wxID_ANY);
        hostCtrl_->SetToolTip("IP-адрес шлюза, например 192.168.1.100.");
        tcpGrid->Add(hostCtrl_, 1, wxEXPAND);

        tcpGrid->Add(new wxStaticText(tcpPanel_, wxID_ANY, "Порт:"),
                     0, wxALIGN_CENTER_VERTICAL);
        portCtrl_ = new wxSpinCtrl(tcpPanel_, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 1, 65535, 502);
        portCtrl_->SetToolTip("Порт Modbus TCP. Обычно 502.");
        tcpGrid->Add(portCtrl_, 0);

        tcpPanel_->SetSizer(tcpGrid);
        v->Add(tcpPanel_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Параметры RTU ---
        rtuPanel_ = new wxPanel(this);
        wxFlexGridSizer* rtuGrid = new wxFlexGridSizer(5, 2, 8, 8);
        rtuGrid->AddGrowableCol(1, 1);

        rtuGrid->Add(new wxStaticText(rtuPanel_, wxID_ANY, "COM-порт:"),
                     0, wxALIGN_CENTER_VERTICAL);
        comChoice_ = new wxComboBox(rtuPanel_, wxID_ANY, "", wxDefaultPosition,
                                    wxDefaultSize, 0, nullptr, wxCB_DROPDOWN);
        comChoice_->SetToolTip("Порт USB-RS485. В списке — порты, которые видит Windows. "
                               "Можно вписать вручную, например COM10.");
        rtuGrid->Add(comChoice_, 1, wxEXPAND);

        rtuGrid->Add(new wxStaticText(rtuPanel_, wxID_ANY, "Скорость, бод:"),
                     0, wxALIGN_CENTER_VERTICAL);
        baudChoice_ = new wxChoice(rtuPanel_, wxID_ANY);
        for (int b : { 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200 })
            baudChoice_->Append(wxString::Format("%d", b));
        baudChoice_->SetToolTip("Скорость линии. У ТРМ251 по умолчанию 9600.");
        rtuGrid->Add(baudChoice_, 0);

        rtuGrid->Add(new wxStaticText(rtuPanel_, wxID_ANY, "Биты данных:"),
                     0, wxALIGN_CENTER_VERTICAL);
        dataBitsChoice_ = new wxChoice(rtuPanel_, wxID_ANY);
        dataBitsChoice_->Append("7");
        dataBitsChoice_->Append("8");
        rtuGrid->Add(dataBitsChoice_, 0);

        rtuGrid->Add(new wxStaticText(rtuPanel_, wxID_ANY, "Чётность:"),
                     0, wxALIGN_CENTER_VERTICAL);
        parityChoice_ = new wxChoice(rtuPanel_, wxID_ANY);
        parityChoice_->Append("нет");
        parityChoice_->Append("чётность");
        parityChoice_->Append("нечётность");
        rtuGrid->Add(parityChoice_, 0);

        rtuGrid->Add(new wxStaticText(rtuPanel_, wxID_ANY, "Стоп-биты:"),
                     0, wxALIGN_CENTER_VERTICAL);
        stopBitsChoice_ = new wxChoice(rtuPanel_, wxID_ANY);
        stopBitsChoice_->Append("1");
        stopBitsChoice_->Append("2");
        rtuGrid->Add(stopBitsChoice_, 0);

        rtuPanel_->SetSizer(rtuGrid);
        v->Add(rtuPanel_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Общие параметры ---
        wxFlexGridSizer* common = new wxFlexGridSizer(1, 2, 8, 8);
        common->AddGrowableCol(1, 1);
        common->Add(new wxStaticText(this, wxID_ANY, "Таймаут ответа, мс:"),
                    0, wxALIGN_CENTER_VERTICAL);
        timeoutCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                      wxDefaultPosition, wxDefaultSize,
                                      wxSP_ARROW_KEYS, 100, 10000, 1000);
        timeoutCtrl_->SetToolTip("Сколько ждать ответа прибора. Для дальней линии "
                                 "ставьте больше (1500-2000 мс).");
        common->Add(timeoutCtrl_, 0);
        v->Add(common, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        enableCheck_ = new wxCheckBox(this, wxID_ANY, "Интерфейс включён (опрашивать)");
        enableCheck_->SetToolTip("Выключенный интерфейс не открывается: печи на нём "
                                 "показываются как «нет связи».");
        v->Add(enableCheck_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

        wxStaticBoxSizer* noteBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Примечание");
        notesField_ = new NotesField(this, wxSize(-1, 120));
        noteBox->Add(notesField_, 1, wxEXPAND | wxALL, 6);
        v->Add(noteBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditConnectionDialog::onOk, this, wxID_OK);
        Bind(wxEVT_CHOICE, &EditConnectionDialog::onTypeChanged, this,
             typeChoice_->GetId());
        nameCtrl_->SetFocus();
    }

    void updateTypePanels() {
        const bool tcp = (typeChoice_->GetSelection() == 0);
        tcpPanel_->Show(tcp);
        rtuPanel_->Show(!tcp);
        Layout();
    }

    void onTypeChanged(wxCommandEvent&) {
        updateTypePanels();
    }

    void fillFrom(const Connection& c) {
        nameCtrl_->SetValue(wxString::FromUTF8(c.name));
        typeChoice_->SetSelection(c.kind == 1 ? 1 : 0);

        hostCtrl_->SetValue(wxString::FromUTF8(c.host));
        portCtrl_->SetValue(c.port > 0 ? c.port : 502);

        comChoice_->Clear();
        for (const auto& p : listComPorts())
            comChoice_->Append(p);
        const wxString cur = wxString::FromUTF8(c.com_port);
        if (!cur.IsEmpty() && comChoice_->FindString(cur) == wxNOT_FOUND)
            comChoice_->Append(cur);
        comChoice_->SetValue(cur.IsEmpty() ? wxString("COM1") : cur);

        const int baudIdx = baudChoice_->FindString(wxString::Format("%d", c.baud));
        baudChoice_->SetSelection(baudIdx != wxNOT_FOUND ? baudIdx : 3);   // 9600

        dataBitsChoice_->SetSelection(c.data_bits == 7 ? 0 : 1);
        parityChoice_->SetSelection(c.parity >= 0 && c.parity <= 2 ? c.parity : 0);
        stopBitsChoice_->SetSelection(c.stop_bits == 2 ? 1 : 0);

        timeoutCtrl_->SetValue(c.timeout_ms > 0 ? c.timeout_ms : 1000);
        enableCheck_->SetValue(c.enable);
        notesField_->setNote(wxString::FromUTF8(c.notes));
    }

    static int selectedBaud(const wxChoice* choice) {
        const int sel = choice->GetSelection();
        if (sel == wxNOT_FOUND) return 9600;
        long v = 9600;
        choice->GetString(sel).ToLong(&v);
        return static_cast<int>(v);
    }

    static int selectedNumber(const wxChoice* choice, int def) {
        const int sel = choice->GetSelection();
        if (sel == wxNOT_FOUND) return def;
        long v = def;
        choice->GetString(sel).ToLong(&v);
        return static_cast<int>(v);
    }

    void onOk(wxCommandEvent&) {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название интерфейса не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return;
        }

        const bool tcp = (typeChoice_->GetSelection() == 0);
        if (tcp) {
            const wxString host = hostCtrl_->GetValue().Trim().Trim(false);
            if (host.IsEmpty()) {
                wxMessageBox("Укажите адрес (host) шлюза.", "Ошибка",
                             wxOK | wxICON_WARNING, this);
                hostCtrl_->SetFocus();
                return;
            }
            c_.host = host.utf8_string();
            c_.port = portCtrl_->GetValue();
        } else {
            wxString com = comChoice_->GetValue().Trim().Trim(false);
            if (com.IsEmpty()) {
                wxMessageBox("Укажите COM-порт, например COM3.", "Ошибка",
                             wxOK | wxICON_WARNING, this);
                comChoice_->SetFocus();
                return;
            }
            c_.com_port  = com.Upper().utf8_string();
            c_.baud      = selectedBaud(baudChoice_);
            c_.data_bits = selectedNumber(dataBitsChoice_, 8);
            c_.parity    = parityChoice_->GetSelection() == wxNOT_FOUND
                           ? 0 : parityChoice_->GetSelection();
            c_.stop_bits = selectedNumber(stopBitsChoice_, 1);
        }

        c_.kind       = tcp ? 0 : 1;
        c_.name       = name.utf8_string();
        c_.timeout_ms = timeoutCtrl_->GetValue();
        c_.enable     = enableCheck_->GetValue();
        c_.notes      = notesField_->note().utf8_string();

        EndModal(wxID_OK);
    }

    Connection&  c_;

    wxTextCtrl*  nameCtrl_ = nullptr;
    wxChoice*    typeChoice_ = nullptr;

    wxPanel*     tcpPanel_ = nullptr;
    wxTextCtrl*  hostCtrl_ = nullptr;
    wxSpinCtrl*  portCtrl_ = nullptr;

    wxPanel*     rtuPanel_ = nullptr;
    wxComboBox*  comChoice_ = nullptr;
    wxChoice*    baudChoice_ = nullptr;
    wxChoice*    dataBitsChoice_ = nullptr;
    wxChoice*    parityChoice_ = nullptr;
    wxChoice*    stopBitsChoice_ = nullptr;

    wxSpinCtrl*  timeoutCtrl_ = nullptr;
    wxCheckBox*  enableCheck_ = nullptr;
    NotesField*  notesField_ = nullptr;
};

} // namespace

// ============================================================
//  ConnectionDialog
// ============================================================
ConnectionDialog::ConnectionDialog(wxWindow* parent, ConnectionRepository& repo)
    : wxDialog(parent, wxID_ANY, "Интерфейсы связи",
               wxDefaultPosition, wxSize(900, 480),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
{
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.connections",
                        wxSize(900, 480), wxSize(640, 360));
    HelpManager::bindF1(this, "connections");
}

void ConnectionDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip("Интерфейсы: TCP-шлюзы и COM-порты RS485. "
                      "Двойной клик — редактирование.");
    list_->AppendColumn("Название",    wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Тип",         wxLIST_FORMAT_LEFT, 70);
    list_->AppendColumn("Подключение", wxLIST_FORMAT_LEFT, 260);
    list_->AppendColumn("Печей",       wxLIST_FORMAT_RIGHT, 70);
    list_->AppendColumn("Вкл",         wxLIST_FORMAT_CENTER, 60);
    list_->AppendColumn("Примечание",  wxLIST_FORMAT_LEFT, 260);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_    = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_   = new wxButton(this, wxID_ANY, "Изменить");
    btnRemove_ = new wxButton(this, wxID_ANY, "Удалить");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnAdd_->SetToolTip("Добавить интерфейс: TCP-шлюз или COM-порт.");
    btnEdit_->SetToolTip("Изменить выбранный интерфейс.");
    btnRemove_->SetToolTip("Удалить интерфейс. Если к нему привязаны печи — "
                           "сначала переназначьте их в «Устройствах».");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,  0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ConnectionDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &ConnectionDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &ConnectionDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &ConnectionDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &ConnectionDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &ConnectionDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &ConnectionDialog::onItemActivated,    this, list_->GetId());

    updateButtons();
}

void ConnectionDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить интерфейсы:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }

    deviceCounts_.clear();
    for (const auto& c : items_) {
        int n = 0;
        if (!repo_.countDevices(c.id, n)) n = 0;
        deviceCounts_.push_back(n);
    }

    fillList();
    updateButtons();
}

wxString ConnectionDialog::connectionText(const Connection& c) const {
    if (c.kind == 1) {
        return wxString::Format("%s, %d, %d-%s-%d",
            wxString::FromUTF8(c.com_port), c.baud, c.data_bits,
            parityText(c.parity), c.stop_bits);
    }
    return wxString::Format("%s:%d", wxString::FromUTF8(c.host), c.port);
}

void ConnectionDialog::fillList() {
    list_->DeleteAllItems();

    long row = 0;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Connection& c = items_[i];
        long id = list_->InsertItem(row, wxString::FromUTF8(c.name));
        list_->SetItem(id, 1, c.kind == 1 ? "RTU" : "TCP");
        list_->SetItem(id, 2, connectionText(c));
        list_->SetItem(id, 3, wxString::Format("%d",
                              i < deviceCounts_.size() ? deviceCounts_[i] : 0));
        list_->SetItem(id, 4, c.enable ? "да" : "");
        list_->SetItem(id, 5, wxString::FromUTF8(c.notes));

        if (!c.enable) list_->SetItemTextColour(id, wxColour(150, 150, 150));
        ++row;
    }
}

void ConnectionDialog::updateButtons() {
    Connection* c = selectedConnection();
    btnEdit_->Enable(c != nullptr);
    btnRemove_->Enable(c != nullptr);
}

Connection* ConnectionDialog::selectedConnection() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

int ConnectionDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return 0;
    return items_[sel].id;
}

// Выделить интерфейс по id после перезагрузки списка и прокрутить к нему.
// Строки в list_ идут в том же порядке, что и items_.
void ConnectionDialog::selectById(int id, bool focus) {
    long row = -1;
    if (id > 0) {
        for (size_t i = 0; i < items_.size(); ++i) {
            if (items_[i].id == id) { row = static_cast<long>(i); break; }
        }
    }

    // Старое выделение снимаем: строки могли сдвинуться или исчезнуть
    const long old = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (old >= 0 && old != row)
        list_->SetItemState(old, 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);

    if (row >= 0) {
        list_->SetItemState(row, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                            wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
        list_->EnsureVisible(row);
    }

    updateButtons();
    if (focus) list_->SetFocus();
}

void ConnectionDialog::onAdd(wxCommandEvent&) {
    Connection c;
    c.sort_order = static_cast<int>(items_.size()) + 1;

    EditConnectionDialog dlg(this, c, true);
    if (dlg.ShowModal() != wxID_OK) return;

    if (!repo_.insert(c)) {
        wxMessageBox("Не удалось добавить интерфейс:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::ConnectionUpdated,
        wxString::Format("Добавлен интерфейс: ID %d '%s' (%s)",
            c.id, wxString::FromUTF8(c.name), connectionText(c)));
    changed_ = true;
    reloadList();
    // Выделяем только что созданный интерфейс
    selectById(c.id, true);
}

void ConnectionDialog::onEdit(wxCommandEvent&) {
    Connection* c = selectedConnection();
    if (!c) return;

    const int keepId = c->id;   // id при правке не меняется: по нему и вернёмся
    const Connection before = *c;
    Connection copy = *c;

    EditConnectionDialog dlg(this, copy, false);
    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }

    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить интерфейс:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    changed_ = true;

    wxString ch;
    EventLog::diff("Название", before.name, copy.name, ch);
    if (before.kind != copy.kind)
        ch += wxString::Format("Тип: %s -> %s; ",
                               before.kind == 1 ? "RTU" : "TCP",
                               copy.kind == 1 ? "RTU" : "TCP");
    if (before.kind == 0 || copy.kind == 0)
        EventLog::diff("Подключение", before.host, copy.host, ch);
    if (before.com_port != copy.com_port)
        EventLog::diff("COM-порт", before.com_port, copy.com_port, ch);
    EventLog::diff("Скорость", before.baud, copy.baud, ch);
    EventLog::diff("Таймаут", before.timeout_ms, copy.timeout_ms, ch);
    EventLog::diff("Включён", before.enable, copy.enable, ch);

    if (!ch.IsEmpty())
        EventLog::write(EventType::ConnectionUpdated,
            wxString::Format("Изменён интерфейс: ID %d '%s': %s",
                copy.id, wxString::FromUTF8(copy.name), ch));

    reloadList();
    // Возвращаемся на ту же строку: канал мог переименоваться, id тот же
    selectById(keepId, true);
}

void ConnectionDialog::onRemove(wxCommandEvent&) {
    Connection* c = selectedConnection();
    if (!c) return;

    // Соседняя строка: её выделим после удаления (следующую, а если удалили
    // последнюю - предыдущую), чтобы не потерять место в списке.
    const long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    int neighborId = 0;
    if (sel >= 0) {
        if (sel + 1 < static_cast<long>(items_.size()))
            neighborId = items_[sel + 1].id;
        else if (sel > 0)
            neighborId = items_[sel - 1].id;
    }

    const int answer = wxMessageBox(
        wxString::Format("Удалить интерфейс «%s» (%s)?",
                         wxString::FromUTF8(c->name), connectionText(*c)),
        "Удаление интерфейса", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (answer != wxYES) return;

    const int id = c->id;
    const wxString name = wxString::FromUTF8(c->name);

    if (!repo_.remove(id)) {
        wxMessageBox("Не удалось удалить интерфейс:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_WARNING, this);
        return;
    }

    EventLog::write(EventType::ConnectionUpdated,
        wxString::Format("Удалён интерфейс: ID %d '%s'", id, name));
    changed_ = true;
    reloadList();
    selectById(neighborId, true);
}

void ConnectionDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void ConnectionDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void ConnectionDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onEdit(dummy);
}
