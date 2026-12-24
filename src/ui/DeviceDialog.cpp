#include "ui/DeviceDialog.h"
#include "ui/PidSetupPanel.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "services/DeviceAddress.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <wx/notebook.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: редактирование одной печи.
//  Подключение теперь задаётся каналом связи (интерфейсом)
//  и Modbus-адресом прибора на этом канале.
// ============================================================
namespace {

class EditDeviceDialog : public wxDialog {
public:
    EditDeviceDialog(wxWindow* parent, Device& d,
                     const std::vector<Connection>& connections,
                     const std::vector<Device>& allDevices,
                     PidTestController* pidController,
                     DeviceManager* deviceManager,
                     Database* db,
                     bool isAdmin)
        : wxDialog(parent, wxID_ANY,
                   wxString::Format("Редактирование: %s", wxString::FromUTF8(d.name)),
                   wxDefaultPosition, wxSize(720, 760),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
        , d_(d)
        , connections_(connections)
        , allDevices_(allDevices)
        , pidController_(pidController)
        , deviceManager_(deviceManager)
        , db_(db)
        , isAdmin_(isAdmin)
    {
        createControls();
        fillFromDevice(d_);
        updateControlsState();
        WindowState::attach(this, "dlg.edit_device",
                            wxSize(720, 760), wxSize(620, 600));
        HelpManager::bindF1(this, "devices");
        updateConflictWarning();
        nameCtrl_->SetFocus();
    }

private:
    void createControls() {
        wxBoxSizer* outer = new wxBoxSizer(wxVERTICAL);
        wxNotebook* notebook = new wxNotebook(this, wxID_ANY);

        wxPanel* page = new wxPanel(notebook);
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* grid = new wxFlexGridSizer(5, 2, 8, 8);
        grid->AddGrowableCol(1, 1);
        grid->AddGrowableRow(4, 1);   // «Примечание» тянется вместе с окном

        // --- Имя ---
        grid->Add(new wxStaticText(page, wxID_ANY, "Имя:"),
                  0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(page, wxID_ANY);
        nameCtrl_->SetToolTip("Понятное имя печи, отображается на плитке "
                              "(например, «Малая печь», «Печь №1»).");
        grid->Add(nameCtrl_, 1, wxEXPAND);

        // --- Канал связи ---
        grid->Add(new wxStaticText(page, wxID_ANY, "Интерфейс:"),
                  0, wxALIGN_CENTER_VERTICAL);
        channelChoice_ = new wxChoice(page, wxID_ANY);
        channelChoice_->Append("(не назначен)");
        for (const auto& c : connections_)
            channelChoice_->Append(wxString::FromUTF8(c.name));
        channelChoice_->SetToolTip(
            "Через какой интерфейс подключена печь. Список задаётся в "
            "«Настройки -> Интерфейсы связи». На одном интерфейсе может быть "
            "несколько печей - их различают по адресу.");
        grid->Add(channelChoice_, 1, wxEXPAND);

        // --- Адрес прибора ---
        grid->Add(new wxStaticText(page, wxID_ANY, "Адрес прибора (Addr):"),
                  0, wxALIGN_CENTER_VERTICAL);
        addrCtrl_ = new wxSpinCtrl(page, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 1, 247, 16);
        addrCtrl_->SetToolTip(
            "Базовый адрес ТРМ251 (Addr) на линии. Обычно 16 (заводской).\n"
            "Прибор занимает 8 адресов подряд: Addr…Addr+7. Поэтому на одной "
            "линии базовые адреса задают с шагом 8: 16, 24, 32…\n"
            "Если диапазон пересекается с другой печью, программа предупредит, "
            "но сохранить адрес не запретит.");
        grid->Add(addrCtrl_, 0);

        // --- Время восстановления связи ---
        grid->Add(new wxStaticText(page, wxID_ANY, "Восстановление связи, с:"),
                  0, wxALIGN_CENTER_VERTICAL);
        recoveryCtrl_ = new wxSpinCtrl(page, wxID_ANY, wxEmptyString,
                                       wxDefaultPosition, wxSize(90, -1),
                                       wxSP_ARROW_KEYS, 0, 600, 30);
        recoveryCtrl_->SetToolTip(
            "Сколько секунд ждать связи, прежде чем поднимать тревогу. "
            "На плитке в это время идёт полоска «Соединение...». "
            "0 - тревога сразу, без ожидания. Для печи по Wi-Fi ставьте "
            "больше (например, 40), для линии RS485 хватает 15-20.");
        grid->Add(recoveryCtrl_, 0);

        // --- Примечание ---
        grid->Add(new wxStaticText(page, wxID_ANY, "Примечание:"),
                  0, wxALIGN_TOP);
        notesField_ = new NotesField(page, wxSize(-1, 140));
        grid->Add(notesField_, 1, wxEXPAND);

        v->Add(grid, 1, wxEXPAND | wxALL, 12);

        // --- Предупреждение о конфликте адресов на линии ---
        // Показывается только при пересечении диапазонов Addr…Addr+7.
        conflictWarn_ = new wxStaticText(page, wxID_ANY, wxEmptyString);
        {
            wxFont wf = conflictWarn_->GetFont();
            wf.SetWeight(wxFONTWEIGHT_BOLD);
            conflictWarn_->SetFont(wf);
            conflictWarn_->SetForegroundColour(wxColour(190, 40, 0));
            conflictWarn_->Hide();
        }
        v->Add(conflictWarn_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Включено ---
        enableCheck_ = new wxCheckBox(page, wxID_ANY, "Устройство включено (подключаться)");
        enableCheck_->SetToolTip(
            "Включённая печь появляется на плитке главного окна. Опрос "
            "оператор разрешает выключателем «Включена / Отключена» на самой "
            "плитке: пока там «Отключена», печь не опрашивается и не поднимает "
            "тревогу. Выключенная здесь - не подключается и плитки не имеет.");
        v->Add(enableCheck_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Предупреждение ---
        wxStaticText* warn = new wxStaticText(page, wxID_ANY,
            "Внимание: интерфейс и адрес нельзя менять, пока устройство включено.\n"
            "Сначала снимите галочку «Включено».");
        wxFont f = warn->GetFont();
        f.SetStyle(wxFONTSTYLE_ITALIC);
        warn->SetFont(f);
        warn->SetForegroundColour(wxColour(120, 120, 120));
        v->Add(warn, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

        page->SetSizer(v);
        notebook->AddPage(page, "Печь", true);

        // Калибровка ПИД — опасная операция с нагревом, только администратор.
        if (isAdmin_) {
            wxPanel* pidPage = new wxPanel(notebook);
            wxBoxSizer* pv = new wxBoxSizer(wxVERTICAL);
            if (pidController_ && deviceManager_ && db_) {
                pidPanel_ = new PidSetupPanel(pidPage, d_.id, pidController_,
                                              deviceManager_, db_);
                pv->Add(pidPanel_, 1, wxEXPAND);
            } else {
                pv->Add(new wxStaticText(pidPage, wxID_ANY,
                    "Калибровка ПИД недоступна в этом режиме."), 0, wxALL, 12);
            }
            pidPage->SetSizer(pv);
            notebook->AddPage(pidPage, "Калибровка ПИД", false);
        }

        outer->Add(notebook, 1, wxEXPAND | wxALL, 8);
        outer->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
               wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        SetSizer(outer);

        Bind(wxEVT_BUTTON, &EditDeviceDialog::onOk, this, wxID_OK);
        Bind(wxEVT_CHECKBOX, &EditDeviceDialog::onEnableToggle, this);
        Bind(wxEVT_SIZE, &EditDeviceDialog::onSize, this);
        addrCtrl_->Bind(wxEVT_SPINCTRL, &EditDeviceDialog::onAddressChanged, this);
        addrCtrl_->Bind(wxEVT_TEXT, &EditDeviceDialog::onAddressChanged, this);
        channelChoice_->Bind(wxEVT_CHOICE, &EditDeviceDialog::onAddressChanged, this);
    }

    void fillFromDevice(const Device& d) {
        nameCtrl_->SetValue(wxString::FromUTF8(d.name));
        notesField_->setNote(wxString::FromUTF8(d.notes));
        addrCtrl_->SetValue(d.addr > 0 ? d.addr : 16);
        recoveryCtrl_->SetValue(d.recovery_sec);
        enableCheck_->SetValue(d.enable);

        channelChoice_->SetSelection(0);
        for (size_t i = 0; i < connections_.size(); ++i)
            if (connections_[i].id == d.connection_id) {
                channelChoice_->SetSelection(static_cast<int>(i) + 1);
                break;
            }
    }

    void updateControlsState() {
        const bool enable = enableCheck_->GetValue();
        channelChoice_->Enable(!enable);
        addrCtrl_->Enable(!enable);
    }

    void onEnableToggle(wxCommandEvent&) {
        updateControlsState();
    }

    void onAddressChanged(wxCommandEvent&) {
        updateConflictWarning();
    }

    void onSize(wxSizeEvent& event) {
        event.Skip();
        wrapConflictWarning();
    }

    int currentConnectionId() const {
        const int sel = channelChoice_->GetSelection();
        if (sel > 0 && sel - 1 < static_cast<int>(connections_.size()))
            return connections_[sel - 1].id;
        return 0;
    }

    std::string currentConnectionName() const {
        const int sel = channelChoice_->GetSelection();
        if (sel > 0 && sel - 1 < static_cast<int>(connections_.size()))
            return connections_[sel - 1].name;
        return std::string();
    }

    // Текст предупреждения для текущих значений формы (пустой — конфликтов нет).
    std::string currentConflictWarning() const {
        return tpm251addr::formatAddressConflictWarning(
            allDevices_, d_.id, currentConnectionId(),
            addrCtrl_->GetValue(), currentConnectionName());
    }

    // Пересобрать перенос строк под текущую ширину окна.
    void wrapConflictWarning() {
        if (conflictRaw_.IsEmpty()) return;
        const int width = std::max(120, GetClientSize().x - 2 * 12 - 4);
        if (width == conflictWrapWidth_) return;
        conflictWrapWidth_ = width;
        conflictWarn_->SetLabel(conflictRaw_);
        conflictWarn_->Wrap(width);
        Layout();
    }

    void updateConflictWarning() {
        const std::string warning = currentConflictWarning();
        conflictRaw_ = wxString::FromUTF8(warning.c_str());
        conflictWrapWidth_ = -1;
        conflictWarn_->SetLabel(conflictRaw_);
        if (conflictRaw_.IsEmpty()) {
            conflictWarn_->Hide();
            Layout();
            return;
        }

        conflictWarn_->Show();
        wrapConflictWarning();
        Layout();

        // Длинное предупреждение не должно обрезаться по высоте, если окно
        // маленькое. Ширину не увеличиваем: текст переносится по текущей.
        const wxSize need = GetSizer()->GetMinSize();
        const wxSize cur = GetClientSize();
        if (need.y > cur.y)
            SetClientSize(cur.x, need.y);
    }

    void onOk(wxCommandEvent&) {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Имя не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return;
        }

        const bool enable = enableCheck_->GetValue();
        const int sel = channelChoice_->GetSelection();
        int connectionId = 0;
        if (sel > 0 && sel - 1 < static_cast<int>(connections_.size()))
            connectionId = connections_[sel - 1].id;

        if (enable && connectionId == 0) {
            wxMessageBox("Нельзя включить печь без интерфейса связи.\n"
                         "Выберите интерфейс или добавьте его в "
                         "«Настройки -> Интерфейсы связи».", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            channelChoice_->SetFocus();
            return;
        }

        // Адрес с конфликтом сохранить можно, но сначала предупреждаем ещё раз.
        const std::string warning = currentConflictWarning();
        if (!warning.empty()) {
            const int answer = wxMessageBox(
                wxString::FromUTF8(warning.c_str()) +
                    wxT("\n\nВсё равно сохранить этот адрес?"),
                wxT("Конфликт адресов ТРМ251"),
                wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
            if (answer != wxYES) {
                addrCtrl_->SetFocus();
                return;
            }
        }

        d_.name          = name.utf8_string();
        d_.connection_id = connectionId;
        d_.addr          = addrCtrl_->GetValue();
        d_.recovery_sec  = recoveryCtrl_->GetValue();
        d_.enable        = enable;
        d_.notes         = notesField_->note().utf8_string();
        if (pidPanel_) pidPanel_->applyToDevice(d_);

        EndModal(wxID_OK);
    }

    Device&                        d_;
    const std::vector<Connection>& connections_;
    const std::vector<Device>&     allDevices_;
    PidTestController*             pidController_ = nullptr;
    DeviceManager*                 deviceManager_ = nullptr;
    Database*                      db_ = nullptr;
    bool                           isAdmin_ = false;

    wxTextCtrl* nameCtrl_ = nullptr;
    wxChoice*   channelChoice_ = nullptr;
    wxSpinCtrl* addrCtrl_ = nullptr;
    wxSpinCtrl* recoveryCtrl_ = nullptr;
    NotesField* notesField_ = nullptr;
    wxCheckBox* enableCheck_ = nullptr;
    wxStaticText* conflictWarn_ = nullptr;
    wxString conflictRaw_;
    int conflictWrapWidth_ = -1;
    PidSetupPanel* pidPanel_ = nullptr;
};

} // namespace

// ============================================================
//  DeviceDialog
// ============================================================
DeviceDialog::DeviceDialog(wxWindow* parent,
                           DeviceRepository& repo,
                           ConnectionRepository& connections,
                           PidTestController* pidController,
                           DeviceManager* deviceManager,
                           Database* db,
                           bool isAdmin)
    : wxDialog(parent, wxID_ANY, "Устройства (печи)",
               wxDefaultPosition, wxSize(900, 500),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , connectionsRepo_(connections)
    , pidController_(pidController)
    , deviceManager_(deviceManager)
        , db_(db)
        , isAdmin_(isAdmin)
{
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.devices",
                        wxSize(900, 500), wxSize(640, 360));
    HelpManager::bindF1(this, "devices");
}

void DeviceDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip("Печи и их подключение. Двойной клик - редактирование.\n"
                      "Красный цвет и «(!)» у адреса - диапазон адресов ТРМ251 "
                      "пересекается с другой печью на том же интерфейсе.");
    list_->AppendColumn("№",          wxLIST_FORMAT_CENTER, 40);
    list_->AppendColumn("Имя",        wxLIST_FORMAT_LEFT, 160);
    list_->AppendColumn("Интерфейс",  wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Адрес",      wxLIST_FORMAT_RIGHT, 70);
    list_->AppendColumn("Восст., с",  wxLIST_FORMAT_RIGHT, 80);
    list_->AppendColumn("Вкл",        wxLIST_FORMAT_CENTER, 60);
    list_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 280);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    // --- Сводка проверки адресов ---
    // Без конфликтов здесь серая подсказка о правиле, с конфликтами — красное
    // предупреждение с именами печей.
    conflictSummary_ = new wxStaticText(this, wxID_ANY, wxEmptyString);
    v->Add(conflictSummary_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnEdit_  = new wxButton(this, wxID_ANY, "Изменить");
    btnEdit_->SetToolTip("Открыть форму редактирования выбранной печи. "
                         "Можно дважды кликнуть по строке.");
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
    Bind(wxEVT_SIZE,                 &DeviceDialog::onSize,             this);

    updateButtons();
}

wxString DeviceDialog::connectionName(int connectionId) const {
    for (const auto& c : connections_)
        if (c.id == connectionId) return wxString::FromUTF8(c.name);
    return wxString("(не назначен)");
}

wxString DeviceDialog::connectionState(int connectionId) const {
    for (const auto& c : connections_)
        if (c.id == connectionId)
            return c.enable ? wxString() : wxString(" (интерфейс выключен)");
    return wxString();
}

void DeviceDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const Device& a, const Device& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0); break;
        case 1: cmp = a.name.compare(b.name); break;
        case 2: cmp = connectionName(a.connection_id).compare(
                      connectionName(b.connection_id)); break;
        case 3: cmp = (a.addr < b.addr) ? -1 : (a.addr > b.addr ? 1 : 0); break;
        case 4: cmp = (a.recovery_sec < b.recovery_sec) ? -1
                      : (a.recovery_sec > b.recovery_sec ? 1 : 0); break;
        case 5: cmp = (a.enable < b.enable) ? -1 : (a.enable > b.enable ? 1 : 0); break;
        case 6: cmp = a.notes.compare(b.notes); break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void DeviceDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "№", "Имя", "Интерфейс", "Адрес", "Восст., с",
                        "Вкл", "Примечание" };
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

    // Печь в конфликте, если её диапазон [Addr..Addr+7] пересекается
    // с диапазоном другой печи на том же интерфейсе.
    std::vector<bool> inConflict(items_.size(), false);
    for (size_t i = 0; i < items_.size(); ++i) {
        const Device& d = items_[i];
        inConflict[i] = !tpm251addr::findAddressConflicts(
            items_, d.id, d.connection_id, d.addr).empty();
    }

    long row = 0;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Device& d = items_[i];
        const bool conflict = inConflict[i];
        long id = list_->InsertItem(row, wxString::Format("%d", d.id));
        list_->SetItem(id, 1, wxString::FromUTF8(d.name));
        list_->SetItem(id, 2, connectionName(d.connection_id) +
                              connectionState(d.connection_id));
        list_->SetItem(id, 3, conflict ? wxString::Format("%d (!)", d.addr)
                                       : wxString::Format("%d", d.addr));
        list_->SetItem(id, 4, wxString::Format("%d", d.recovery_sec));
        list_->SetItem(id, 5, d.enable ? "да" : "");
        list_->SetItem(id, 6, wxString::FromUTF8(d.notes));

        if (conflict) list_->SetItemTextColour(id, wxColour(190, 40, 0));
        else if (!d.enable) list_->SetItemTextColour(id, wxColour(150, 150, 150));
        ++row;
    }

    updateConflictSummary();
}

// Перенести сводку под текущую ширину окна.
void DeviceDialog::wrapConflictSummary() {
    if (summaryRaw_.IsEmpty()) return;
    const int clientW = GetClientSize().x;
    const int width = std::max(200, (clientW > 100 ? clientW : 900) - 2 * 10 - 6);
    if (width == summaryWrapWidth_) return;
    summaryWrapWidth_ = width;
    conflictSummary_->SetLabel(summaryRaw_);
    conflictSummary_->Wrap(width);
}

// Серая подсказка о правиле адресации; при конфликтах — красное
// предупреждение с именами печей и их базовыми адресами.
void DeviceDialog::updateConflictSummary() {
    const std::string conflicts =
        tpm251addr::formatAllAddressConflicts(items_, connections_);

    wxFont f = conflictSummary_->GetFont();
    f.SetWeight(conflicts.empty() ? wxFONTWEIGHT_NORMAL : wxFONTWEIGHT_BOLD);
    conflictSummary_->SetFont(f);

    if (conflicts.empty()) {
        conflictSummary_->SetForegroundColour(wxColour(120, 120, 120));
        summaryRaw_ = wxString::FromUTF8(tpm251addr::addressRuleHint().c_str());
    } else {
        conflictSummary_->SetForegroundColour(wxColour(190, 40, 0));
        summaryRaw_ = wxString::FromUTF8(conflicts.c_str());
    }

    summaryWrapWidth_ = -1;
    wrapConflictSummary();
    Layout();
}

void DeviceDialog::onSize(wxSizeEvent& event) {
    event.Skip();
    if (summaryRaw_.IsEmpty()) return;
    const int before = summaryWrapWidth_;
    wrapConflictSummary();
    if (summaryWrapWidth_ != before) Layout();
}

void DeviceDialog::reloadList() {
    connections_.clear();
    if (!connectionsRepo_.listAll(connections_)) {
        connections_.clear();
    }

    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить устройства:\n" +
                     wxString::FromUTF8(repo_.lastError()),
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

int DeviceDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return 0;
    return items_[sel].id;
}

// Выделить печь по id после перезагрузки списка и прокрутить к ней.
// Строки в list_ идут в том же порядке, что и items_.
void DeviceDialog::selectById(int id, bool focus) {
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

void DeviceDialog::onEdit(wxCommandEvent&) {
    Device* d = selectedDevice();
    if (!d) return;

    if (connections_.empty()) {
        wxMessageBox("Сначала добавьте интерфейс связи:\n"
                     "Настройки -> Интерфейсы связи.", "Нет интерфейсов",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }

    const int keepId = d->id;   // id печи не меняется: по нему и вернёмся
    Device copy = *d;
    EditDeviceDialog dlg(this, copy, connections_, items_,
                         pidController_, deviceManager_, db_, isAdmin_);

    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }

    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    changed_ = true;

    wxString ch;
    EventLog::diff("Имя",  d->name, copy.name, ch);
    if (d->connection_id != copy.connection_id)
        ch += wxString::Format("Интерфейс: '%s' -> '%s'; ",
                               connectionName(d->connection_id),
                               connectionName(copy.connection_id));
    EventLog::diff("Адрес", d->addr, copy.addr, ch);
    EventLog::diff("Вкл",   d->enable, copy.enable, ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::DeviceUpdated,
            wxString::Format("ID %d '%s': %s",
                d->id, wxString::FromUTF8(d->name.c_str()), ch),
            d->id);

    reloadList();
    // Возвращаемся на ту же строку: печь могла переименоваться, id тот же
    selectById(keepId, true);
}

void DeviceDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void DeviceDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void DeviceDialog::onColumnClick(wxListEvent& event) {
    const int keepId = selectedId();
    int col = event.GetColumn();
    if (col == sortColumn_) {
        sortAsc_ = !sortAsc_;
    } else {
        sortColumn_ = col;
        sortAsc_ = true;
    }
    applySort();
    fillList();
    selectById(keepId, false);
}

void DeviceDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onEdit(dummy);
}
