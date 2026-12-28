#include "ui/RouteDialog.h"
#include "ui/PartDialog.h"
#include "ui/NotesView.h"
#include "ui/SelectDefaultRouteDialog.h"
#include "ui/PrintPreviewDialog.h"
#include "services/EventLog.h"
#include "services/RouteExporter.h"
#include "services/PrintForms.h"
#include "utils/Logger.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <wx/grid.h>
#include <wx/combobox.h>
#include <wx/textctrl.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: просмотр полного текста примечания
// ============================================================
namespace {

// Какую печь показать выбранной: первую, с которой сейчас есть связь.
// Если связи нет ни с одной, остаётся первая по порядку (как было раньше):
// печь всё равно можно выбрать вручную, а «нет связи» видно по ошибке при
// отправке карты.
int pickFurnaceIndex(const std::vector<Device>& furnaces, DeviceManager* devices) {
    if (furnaces.empty()) return -1;
    if (devices) {
        for (size_t i = 0; i < furnaces.size(); ++i)
            if (devices->getState(furnaces[i].id).connected)
                return static_cast<int>(i);
    }
    return 0;
}

class NoteViewDialog : public wxDialog {
public:
    NoteViewDialog(wxWindow* parent, const wxString& title, const wxString& text)
        : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxSize(640, 420),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
        wxTextCtrl* textCtrl = new wxTextCtrl(this, wxID_ANY, text,
                                              wxDefaultPosition, wxDefaultSize,
                                              wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
        v->Add(textCtrl, 1, wxEXPAND | wxALL, 8);
        v->Add(CreateButtonSizer(wxOK), 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        SetSizer(v);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_OK); }, wxID_OK);
        CentreOnParent();
        HelpManager::bindF1(this, "notes");
    }
};

// ============================================================
//  Загрузка карты в прибор: операция 1 -> программа 1,
//  операция 2 -> программа 2, операция 3 -> программа 3.
//  Незаполненные операции обнуляют соответствующую программу.
//  Одна функция и для карточки карты, и для списка карт.
// ============================================================
bool sendRouteToFurnace(wxWindow* parent,
                        DeviceManager* devices,
                        const Device& dev,
                        PartRepository& parts,
                        const int partIds[3],
                        const wxString& routeName,
                        const wxString& caption,
                        int& sent, int& cleared)
{
    sent = 0;
    cleared = 0;
    if (!devices) return false;

    // Сколько операций реально готово к отправке
    int ready = 0;
    for (int i = 0; i < 3; ++i) {
        if (partIds[i] <= 0) continue;
        Part p;
        if (parts.getById(partIds[i], p) && !p.steps.empty()) ++ready;
    }
    if (ready == 0) {
        wxMessageBox("Ни одна операция не содержит рецепта с шагами.\n"
                     "Отправлять нечего.", caption, wxOK | wxICON_WARNING, parent);
        return false;
    }

    const DeviceState st = devices->getState(dev.id);
    if (!st.connected) {
        wxMessageBox(wxString::Format("Нет связи с устройством \"%s\".\n%s",
                         wxString::FromUTF8(dev.name),
                         wxString::FromUTF8(st.error)),
                     caption, wxOK | wxICON_ERROR, parent);
        return false;
    }
    // Загружать можно в «Стоп» (0) и в «Завершено» (3): во втором случае
    // прибор сам снимется с завершения перед записью.
    if (st.mode != 0 && st.mode != 3) {
        wxMessageBox(wxString::Format("Прибор не в режиме «Стоп» (режим %d).\n"
                                      "Остановите программу и повторите загрузку.", st.mode),
                     caption, wxOK | wxICON_WARNING, parent);
        return false;
    }

    const int answer = wxMessageBox(
        wxString::Format("Загрузить карту \"%s\" в устройство \"%s\"?\n\n"
                         "Готовых рецептов: %d из 3.\n"
                         "Операция 1 -> программа 1 и так далее. "
                         "Незаполненные программы будут обнулены.",
                         routeName, wxString::FromUTF8(dev.name), ready),
        caption, wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, parent);
    if (answer != wxYES) return false;

    for (int i = 0; i < 3; ++i) {
        Part part;
        const bool hasPart = partIds[i] > 0
                             && parts.getById(partIds[i], part)
                             && !part.steps.empty();

        DeviceCommand cmd;
        cmd.type  = CommandType::LoadProgram;
        cmd.slot  = i + 1;
        cmd.t_scl = 0;
        if (hasPart) cmd.steps = part.steps;

        devices->sendCommand(dev.id, cmd);

        if (hasPart) {
            ++sent;
            EventLog::write(EventType::ProgramLoaded,
                wxString::Format("Устройство %d, программа %d: '%s'",
                    dev.id, i + 1, wxString::FromUTF8(part.name)), dev.id);
        } else {
            ++cleared;
            EventLog::write(EventType::ProgramLoaded,
                wxString::Format("Устройство %d, программа %d: обнуление",
                    dev.id, i + 1), dev.id);
        }
    }

    Logger::info(wxString::Format(
        "Отправка карты '%s' в устройство %d: рецептов %d, обнулено программ %d",
        routeName, dev.id, sent, cleared));

    wxMessageBox(wxString::Format(
                     "Команды поставлены в очередь для устройства \"%s\":\n"
                     "рецептов %d, обнулено программ %d.\n\n"
                     "Результат записи появится в сообщениях по мере выполнения.",
                     wxString::FromUTF8(dev.name), sent, cleared),
                 caption, wxOK | wxICON_INFORMATION, parent);
    return true;
}

// ============================================================
//  Вспомогательный диалог: редактирование одной карты
// ============================================================
class EditRouteDialog : public wxDialog {
public:
    EditRouteDialog(wxWindow* parent, Route& r, bool isNew,
                    PartRepository& parts,
                    MaterialRepository& materials,
                    ModeRepository& modes,
                    CoolingRepository& cooling,
                    DefaultRepository& defaults,
                    DefaultRouteRepository& defaultRoutes,
                    RouteRepository& routeRepo,
                    DeviceManager* devices,
                    const std::vector<Device>& furnaces,
                    CurveRepository* curves,
                    ExclusionRepository* exclusions)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новая технологическая карта"
                         : "Редактирование технологической карты",
                   wxDefaultPosition, wxSize(940, 700),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , r_(r)
        , parts_(parts)
        , materials_(materials)
        , modes_(modes)
        , cooling_(cooling)
        , defaults_(defaults)
        , defaultRoutes_(defaultRoutes)
        , routeRepo_(routeRepo)
        , devices_(devices)
        , furnaces_(furnaces)
        , curves_(curves)
        , exclusions_(exclusions)
    {
        materials.listVisible(materials_list_);
        modes.listVisible(modes_list_);

        // Скелет и рецепты из r_. Номер строки = номер программы,
        // поэтому пустые строки «в середине» не выкидываем.
        const int m[3] = { r.mode1_id, r.mode2_id, r.mode3_id };
        const int p[3] = { r.part1_id, r.part2_id, r.part3_id };
        int last = -1;
        for (int i = 0; i < 3; ++i)
            if (m[i] > 0 || p[i] > 0) last = i;
        for (int i = 0; i <= last; ++i) {
            modeIds_.push_back(m[i]);
            partIds_.push_back(p[i]);
        }

        createControls();
        fillFromRoute(r_);
        WindowState::attach(this, "dlg.edit_route",
                            wxSize(940, 700), wxSize(760, 560));
        HelpManager::bindF1(this, "routes");
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        // --- Верхняя часть: название, материал, твёрдость, толщина ---
        wxFlexGridSizer* top = new wxFlexGridSizer(4, 2, 8, 8);
        top->AddGrowableCol(1, 1);

        top->Add(new wxStaticText(this, wxID_ANY, "Название карты:"), 0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY);
        top->Add(nameCtrl_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Материал:"), 0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_list_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        top->Add(materialChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Целевая твёрдость, HRC:"), 0, wxALIGN_CENTER_VERTICAL);
        hardTargetCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                         wxDefaultPosition, wxDefaultSize,
                                         wxSP_ARROW_KEYS, 0, 70, 0);
        top->Add(hardTargetCtrl_, 0);

        top->Add(new wxStaticText(this, wxID_ANY, "Толщина, мм:"), 0, wxALIGN_CENTER_VERTICAL);
        thicknessCtrl_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
                                              wxDefaultPosition, wxDefaultSize,
                                              wxSP_ARROW_KEYS, 0.0, 500.0, 0.0, 0.1);
        thicknessCtrl_->SetDigits(1);
        top->Add(thicknessCtrl_, 0);

        v->Add(top, 0, wxEXPAND | wxALL, 12);

        // --- Область «Тех.карта» ---
        wxStaticBoxSizer* box = new wxStaticBoxSizer(wxVERTICAL, this, "Тех.карта");

        opsGrid_ = new wxGrid(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 170));
        opsGrid_->CreateGrid(0, 4);
        opsGrid_->SetRowLabelSize(0);
        opsGrid_->SetColLabelValue(0, "№");
        opsGrid_->SetColLabelValue(1, "Режим");
        opsGrid_->SetColLabelValue(2, "Рецепт");
        opsGrid_->SetColLabelValue(3, "Примечание");
        opsGrid_->SetColSize(0, 40);
        opsGrid_->SetColSize(1, 210);
        opsGrid_->SetColSize(2, 300);
        opsGrid_->SetColSize(3, 300);
        opsGrid_->SetDefaultRowSize(26);

        box->Add(opsGrid_, 1, wxEXPAND | wxALL, 6);

        // Кнопки под таблицей
        wxBoxSizer* opsButtons = new wxBoxSizer(wxHORIZONTAL);
        btnAddOp_       = new wxButton(this, wxID_ANY, "Добавить");
        btnDeleteOp_    = new wxButton(this, wxID_ANY, "Удалить");
        btnFromCatalog_ = new wxButton(this, wxID_ANY, "Подобрать");

        btnAddOp_->SetToolTip("Добавить строку операции (не более трёх — по числу программ ТРМ251).");
        btnDeleteOp_->SetToolTip("Удалить выбранную операцию.");
        btnFromCatalog_->SetToolTip("Заполнить скелет карты из справочника по материалу и целевой твёрдости.");

        opsButtons->Add(btnAddOp_,        0, wxRIGHT, 6);
        opsButtons->Add(btnDeleteOp_,     0, wxRIGHT, 6);
        opsButtons->AddStretchSpacer();
        opsButtons->Add(btnFromCatalog_,  0);

        box->Add(opsButtons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        // proportion = 1: при растягивании окна таблица занимает всё лишнее место
        v->Add(box, 1, wxEXPAND | wxLEFT | wxRIGHT, 12);

        // --- Примечание карты ---
        wxStaticBoxSizer* noteBox = new wxStaticBoxSizer(wxVERTICAL, this, "Примечание карты");
        notesField_ = new NotesField(this, wxSize(-1, 120));
        noteBox->Add(notesField_, 1, wxEXPAND | wxALL, 6);
        v->Add(noteBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Отправка карты в прибор ---
        wxBoxSizer* sendRow = new wxBoxSizer(wxHORIZONTAL);
        sendRow->Add(new wxStaticText(this, wxID_ANY, "Устройство:"),
                     0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

        furnaceChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& d : furnaces_)
            furnaceChoice_->Append(wxString::FromUTF8(d.name));
        const int furnacePick = pickFurnaceIndex(furnaces_, devices_);
        if (furnacePick >= 0) furnaceChoice_->SetSelection(furnacePick);
        sendRow->Add(furnaceChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

        btnSend_ = new wxButton(this, wxID_ANY, "Загрузить карту");
        btnSend_->SetToolTip(
            "Записать рецепты карты в прибор: операция 1 -> программа 1, "
            "операция 2 -> программа 2, операция 3 -> программа 3. "
            "Пустые операции обнуляют соответствующую программу прибора.");
        sendRow->AddStretchSpacer();
        sendRow->Add(btnSend_, 0);

        v->Add(sendRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Кнопки OK / Cancel ---
        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
        SetSizer(v);

        // --- События ---
        Bind(wxEVT_BUTTON, &EditRouteDialog::onOk,          this, wxID_OK);
        Bind(wxEVT_BUTTON, &EditRouteDialog::onAddOp,       this, btnAddOp_->GetId());
        Bind(wxEVT_BUTTON, &EditRouteDialog::onDeleteOp,    this, btnDeleteOp_->GetId());
        Bind(wxEVT_BUTTON, &EditRouteDialog::onFromCatalog, this, btnFromCatalog_->GetId());
        Bind(wxEVT_BUTTON, &EditRouteDialog::onSend,        this, btnSend_->GetId());
        Bind(wxEVT_GRID_CELL_LEFT_CLICK, &EditRouteDialog::onGridLeftClick,   this, opsGrid_->GetId());
        Bind(wxEVT_GRID_CELL_CHANGED,    &EditRouteDialog::onGridCellChanged, this, opsGrid_->GetId());

        // Колонки пересчитываем при изменении размера таблицы
        opsGrid_->Bind(wxEVT_SIZE, &EditRouteDialog::onGridSize, this);

        // Отправка доступна, только если карточке передали печи
        btnSend_->Enable(devices_ != nullptr && !furnaces_.empty());

        nameCtrl_->SetFocus();
        CallAfter([this] { layoutColumns(); });
    }

    // --- Имена сущностей по id ---
    wxString modeName(int modeId) const {
        for (const auto& m : modes_list_)
            if (m.id == modeId) return wxString::FromUTF8(m.name);
        return modeId > 0 ? wxString("(режим не найден)") : wxString();
    }

    wxString partName(int partId) const {
        if (partId <= 0) return "(не заполнено)";
        Part p;
        if (parts_.getById(partId, p)) return wxString::FromUTF8(p.name);
        return "(рецепт не найден)";
    }

    wxString partNotes(int partId) const {
        if (partId <= 0) return wxString();
        Part p;
        if (!parts_.getById(partId, p)) return wxString();
        return wxString::FromUTF8(p.notes);
    }

    // Текст примечания для ячейки: без переносов строк, целиком
    // (ячейка обрезает сама по ширине колонки)
    wxString partNotesCell(int partId) const {
        wxString full = partNotes(partId);
        full.Replace("\r\n", " ");
        full.Replace("\n", " ");
        full.Replace("\r", " ");
        return full;
    }

    int currentMaterialId() const {
        int sel = materialChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(materials_list_.size())) return 0;
        return materials_list_[sel].id;
    }

    void fillFromRoute(const Route& r) {
        nameCtrl_->SetValue(wxString::FromUTF8(r.name));
        notesField_->setNote(wxString::FromUTF8(r.notes));
        hardTargetCtrl_->SetValue(r.hard_target);
        thicknessCtrl_->SetValue(r.thickness);

        for (size_t i = 0; i < materials_list_.size(); ++i)
            if (materials_list_[i].id == r.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        refreshOpsList();
    }

    void refreshOpsList() {
        const int rows = static_cast<int>(modeIds_.size());
        const int old  = opsGrid_->GetNumberRows();

        opsGrid_->BeginBatch();
        if (old > 0) opsGrid_->DeleteRows(0, old);
        if (rows > 0) opsGrid_->AppendRows(rows);

        // Список режимов для выпадающего списка
        wxArrayString modeNames;
        for (const auto& m : modes_list_)
            modeNames.Add(wxString::FromUTF8(m.name));

        for (int i = 0; i < rows; ++i) {
            opsGrid_->SetCellValue(i, 0, wxString::Format("%d", i + 1));
            opsGrid_->SetReadOnly(i, 0, true);

            // Режим: пусто либо имя, редактируется выбором из списка
            opsGrid_->SetCellValue(i, 1, modeName(modeIds_[i]));
            {
                wxGridCellAttr* attr = new wxGridCellAttr();
                if (!modeNames.IsEmpty())
                    attr->SetEditor(new wxGridCellChoiceEditor(modeNames, false));
                opsGrid_->SetAttr(i, 1, attr);
            }
            opsGrid_->SetReadOnly(i, 1, modeNames.IsEmpty());

            opsGrid_->SetCellValue(i, 2, partName(partIds_[i]));
            opsGrid_->SetReadOnly(i, 2, true);

            opsGrid_->SetCellValue(i, 3, partNotesCell(partIds_[i]));
            opsGrid_->SetReadOnly(i, 3, true);
        }
        opsGrid_->EndBatch();
        opsGrid_->Refresh();

        if (rows > 0) opsGrid_->SetGridCursor(rows - 1, 1);
        btnAddOp_->Enable(rows < 3);
        btnDeleteOp_->Enable(rows > 0);
    }

    int selectedRow() const {
        int row = opsGrid_->GetGridCursorRow();
        if (row < 0 || row >= static_cast<int>(modeIds_.size())) return -1;
        return row;
    }

    void onGridLeftClick(wxGridEvent& event) {
        const int row = event.GetRow();
        const int col = event.GetCol();
        if (row < 0 || row >= static_cast<int>(modeIds_.size())) { event.Skip(); return; }

        if (col == 1) {
            // Режим: сразу открыть выпадающий список
            opsGrid_->SetGridCursor(row, col);
            opsGrid_->EnableCellEditControl();
            wxGridCellEditor* ed = opsGrid_->GetCellEditor(row, col);
            if (ed) {
                if (wxComboBox* cb = dynamic_cast<wxComboBox*>(ed->GetControl()))
                    cb->Popup();
            }
            return;
        }
        if (col == 2) {
            // Рецепт: открыть список рецептов с предустановленными фильтрами
            openPartPicker(row);
            return;
        }
        if (col == 3) {
            // Примечание: показать полный текст
            showPartNotes(row);
            return;
        }
        event.Skip();
    }

    void onGridCellChanged(wxGridEvent& event) {
        const int row = event.GetRow();
        const int col = event.GetCol();
        if (col != 1 || row < 0 || row >= static_cast<int>(modeIds_.size())) {
            event.Skip();
            return;
        }
        const wxString value = opsGrid_->GetCellValue(row, col);
        int id = 0;
        for (const auto& m : modes_list_)
            if (wxString::FromUTF8(m.name) == value) { id = m.id; break; }
        modeIds_[row] = id;
        // Рецепт не сбрасываем: оператор может держать другой рецепт осознанно.
    }

    // Пересчёт ширины колонок: «Рецепт» и «Примечание» делят свободное место,
    // поэтому при растягивании окна примечание становится шире.
    void layoutColumns() {
        const int width = opsGrid_->GetClientSize().x;
        if (width <= 0) return;

        const int numW  = 40;
        const int modeW = 210;
        int rest = width - numW - modeW - 4;
        if (rest < 180) rest = 180;

        const int noteW = rest * 55 / 100;
        const int partW = rest - noteW;

        opsGrid_->SetColSize(0, numW);
        opsGrid_->SetColSize(1, modeW);
        opsGrid_->SetColSize(2, partW);
        opsGrid_->SetColSize(3, noteW);
    }

    void onGridSize(wxSizeEvent& event) {
        event.Skip();
        CallAfter([this] { layoutColumns(); });
    }

    void openPartPicker(int row) {
        if (modeIds_[row] <= 0) {
            wxMessageBox("Сначала выберите режим для этой операции.",
                         "Выбор рецепта", wxOK | wxICON_INFORMATION, this);
            return;
        }

        PartDialog dlg(this, parts_, materials_, modes_, cooling_, defaults_,
                       false, row + 1, currentMaterialId(), modeIds_[row],
                       thicknessCtrl_->GetValue(), hardTargetCtrl_->GetValue(),
                       partIds_[row],   // текущий рецепт операции - его и выделим
                       curves_, exclusions_);
        if (dlg.ShowModal() != wxID_OK) {
            // Отмена: карта не менялась, но курсор вернём в ту же ячейку
            if (row < opsGrid_->GetNumberRows()) {
                opsGrid_->SetGridCursor(row, 2);
                opsGrid_->SetFocus();
            }
            return;
        }

        partIds_[row] = dlg.selectedPart().id;
        refreshOpsList();

        // Карта тоже не должна терять место: курсор на той же ячейке «Рецепт»
        if (row < opsGrid_->GetNumberRows()) {
            opsGrid_->SetGridCursor(row, 2);
            opsGrid_->SetFocus();
        }
    }

    void showPartNotes(int row) {
        if (partIds_[row] <= 0) return;
        Part p;
        if (!parts_.getById(partIds_[row], p)) return;

        wxString text = wxString::FromUTF8(p.notes);
        if (text.Trim().IsEmpty()) {
            wxMessageBox("У этого рецепта нет примечания.", "Примечание рецепта",
                         wxOK | wxICON_INFORMATION, this);
            return;
        }
        NoteViewDialog dlg(this, "Примечание рецепта: " + wxString::FromUTF8(p.name), text);
        dlg.ShowModal();
    }

    void onAddOp(wxCommandEvent&) {
        if (static_cast<int>(modeIds_.size()) >= 3) {
            wxMessageBox("Все 3 операции уже добавлены.\n"
                         "Программ в приборе тоже три.",
                         "Добавление", wxOK | wxICON_INFORMATION, this);
            return;
        }
        modeIds_.push_back(0);
        partIds_.push_back(0);
        refreshOpsList();

        // Сразу предложить выбрать режим в новой строке
        const int row = static_cast<int>(modeIds_.size()) - 1;
        opsGrid_->SetGridCursor(row, 1);
        opsGrid_->EnableCellEditControl();
        wxGridCellEditor* ed = opsGrid_->GetCellEditor(row, 1);
        if (ed) {
            if (wxComboBox* cb = dynamic_cast<wxComboBox*>(ed->GetControl()))
                cb->Popup();
        }
    }

    void onDeleteOp(wxCommandEvent&) {
        const int row = selectedRow();
        if (row < 0) return;

        modeIds_.erase(modeIds_.begin() + row);
        partIds_.erase(partIds_.begin() + row);
        refreshOpsList();
    }

    void onFromCatalog(wxCommandEvent&) {
        if (currentMaterialId() == 0) {
            wxMessageBox("Сначала выберите материал.",
                         "Подбор из справочника", wxOK | wxICON_INFORMATION, this);
            return;
        }
        const int target = hardTargetCtrl_->GetValue();

        SelectDefaultRouteDialog dlg(this, defaultRoutes_, currentMaterialId(), target);
        if (dlg.ShowModal() != wxID_OK) return;

        const DefaultRoute& dr = dlg.selectedRoute();

        // Скелет: op1/op2/op3 справочной карты -> режимы операций
        modeIds_.clear();
        partIds_.clear();

        const int opIds[3] = { dr.op1_id, dr.op2_id, dr.op3_id };
        for (int i = 0; i < 3; ++i) {
            if (opIds[i] <= 0) continue;
            Default d;
            if (defaults_.getById(opIds[i], d) && d.mode_id > 0) {
                modeIds_.push_back(d.mode_id);
                partIds_.push_back(0);
            }
        }

        if (modeIds_.empty()) {
            wxMessageBox("В выбранной справочной карте не удалось определить режимы операций.",
                         "Подбор из справочника", wxOK | wxICON_WARNING, this);
            return;
        }
        refreshOpsList();

        // Переносим примечание выбранного шаблона в новую карту. В старых
        // справочниках важный текст мог лежать в «Назначении» — его тоже
        // сохраняем. Если пользователь уже написал своё примечание, не
        // затираем его, а добавляем текст шаблона отдельным абзацем.
        wxString templateNote = wxString::FromUTF8(dr.notes);
        const wxString templatePurpose = wxString::FromUTF8(dr.purpose);
        if (!templatePurpose.IsEmpty() && templatePurpose != templateNote) {
            if (templateNote.IsEmpty()) templateNote = templatePurpose;
            else templateNote += "\n\n" + templatePurpose;
        }
        const wxString current = notesField_->note();
        wxString updated;
        if (current.IsEmpty() || current == lastTemplateNote_) {
            updated = templateNote;
        } else if (templateNote.IsEmpty() || current.Contains(templateNote)) {
            updated = current;
        } else {
            updated = current + "\n\n" + templateNote;
        }
        if (updated != current) notesField_->setNote(updated);
        lastTemplateNote_ = templateNote;
    }

    void onSend(wxCommandEvent&) {
        if (!devices_ || furnaces_.empty()) return;

        const int sel = furnaceChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(furnaces_.size())) {
            wxMessageBox("Выберите устройство.", "Загрузка карты", wxOK | wxICON_INFORMATION, this);
            return;
        }

        int partIds[3] = {0, 0, 0};
        for (int i = 0; i < 3 && i < static_cast<int>(partIds_.size()); ++i)
            partIds[i] = partIds_[i];

        int sent = 0, cleared = 0;
        sendRouteToFurnace(this, devices_, furnaces_[sel], parts_, partIds,
                           nameCtrl_->GetValue(), "Загрузка карты", sent, cleared);
    }

    bool collectToRoute() {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название карты не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return false;
        }

        if (currentMaterialId() == 0) {
            wxMessageBox("Выберите материал.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }

        bool anyMode = false;
        for (int id : modeIds_) if (id > 0) { anyMode = true; break; }
        if (!anyMode) {
            wxMessageBox("Нужна хотя бы одна операция с выбранным режимом.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            return false;
        }

        r_.name        = name.utf8_string();
        r_.material_id = currentMaterialId();
        r_.hard_target = hardTargetCtrl_->GetValue();
        r_.thickness   = thicknessCtrl_->GetValue();
        r_.notes       = notesField_->note().utf8_string();

        // Раскладываем по позициям: номер строки = номер программы
        int modes[3] = {0, 0, 0};
        int parts[3] = {0, 0, 0};
        for (int i = 0; i < static_cast<int>(modeIds_.size()) && i < 3; ++i) {
            modes[i] = modeIds_[i];
            parts[i] = partIds_[i];
        }
        r_.mode1_id = modes[0];  r_.mode2_id = modes[1];  r_.mode3_id = modes[2];
        r_.part1_id = parts[0];  r_.part2_id = parts[1];  r_.part3_id = parts[2];

        return true;
    }

    void onOk(wxCommandEvent&) {
        if (!collectToRoute()) return;

        // Предупреждение, если не все операции заполнены рецептами
        bool allFilled = true;
        int  emptyOps  = 0;
        for (int i = 0; i < static_cast<int>(modeIds_.size()); ++i) {
            if (modeIds_[i] > 0 && partIds_[i] == 0) { allFilled = false; ++emptyOps; }
        }
        if (!allFilled) {
            int r = wxMessageBox(
                wxString::Format("Заполнены не все рецепты (%d).\n"
                                 "Карта будет сохранена как черновик, "
                                 "в устройство уйдут только заполненные операции.\n"
                                 "Продолжить?", emptyOps),
                "Незаполненные операции",
                wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
            if (r != wxYES) return;
        }

        EndModal(wxID_OK);
    }

    Route&                  r_;
    PartRepository&         parts_;
    MaterialRepository&     materials_;
    ModeRepository&         modes_;
    CoolingRepository&      cooling_;
    DefaultRepository&      defaults_;
    DefaultRouteRepository& defaultRoutes_;
    RouteRepository&        routeRepo_;

    std::vector<Material> materials_list_;
    std::vector<Mode>     modes_list_;

    // Позиция в векторе = номер операции (она же номер программы в приборе)
    std::vector<int> modeIds_;
    std::vector<int> partIds_;

    wxTextCtrl*       nameCtrl_;
    wxChoice*         materialChoice_;
    wxSpinCtrl*       hardTargetCtrl_;
    wxSpinCtrlDouble* thicknessCtrl_;
    wxGrid*           opsGrid_;
    wxButton*         btnAddOp_;
    wxButton*         btnDeleteOp_;
    wxButton*         btnFromCatalog_;
    NotesField*       notesField_ = nullptr;
    wxString          lastTemplateNote_;
    wxChoice*         furnaceChoice_;
    wxButton*         btnSend_;

    DeviceManager*          devices_;
    std::vector<Device>     furnaces_;
    CurveRepository*        curves_;
    ExclusionRepository*    exclusions_;
};

} // namespace

// ============================================================
//  RouteDialog
// ============================================================
RouteDialog::RouteDialog(wxWindow* parent,
                         RouteRepository&        repo,
                         PartRepository&         parts,
                         MaterialRepository&     materials,
                         ModeRepository&         modes,
                         CoolingRepository&      cooling,
                         DefaultRepository&      defaults,
                         DefaultRouteRepository& defaultRoutes,
                         DeviceManager*          devices,
                         const std::vector<Device>& furnaces,
                         CurveRepository*        curves,
                         ExclusionRepository*    exclusions,
                         bool exportMode)
    : wxDialog(parent, wxID_ANY, "Технологические карты",
               wxDefaultPosition, wxSize(1000, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , parts_(parts)
    , materials_(materials)
    , modes_(modes)
    , cooling_(cooling)
    , defaults_(defaults)
    , defaultRoutes_(defaultRoutes)
    , devices_(devices)
    , furnaces_(furnaces)
    , curves_(curves)
    , exclusions_(exclusions)
    , exportMode_(exportMode)
{
    materials.listVisible(visibleMaterials_);

    createControls();
    reloadList();
    WindowState::attach(this, "dlg.routes",
                        wxSize(1000, 600), wxSize(820, 460));
    HelpManager::bindF1(this, "routes");
}

void RouteDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Поиск ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Название:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    nameFilter_ = new wxTextCtrl(this, wxID_ANY);
    nameFilter_->SetToolTip("Поиск по вхождению подстроки в название карты.");
    filterRow->Add(nameFilter_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    materialFilter_ = new wxChoice(this, wxID_ANY);
    materialFilter_->Append("Все");
    for (const auto& m : visibleMaterials_)
        materialFilter_->Append(wxString::FromUTF8(m.name));
    materialFilter_->SetSelection(0);
    filterRow->Add(materialFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Твёрдость, HRC:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    hardFrom_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                               wxDefaultPosition, wxSize(70, -1),
                               wxSP_ARROW_KEYS, 0, 70, 0);
    hardFrom_->SetToolTip("Нижняя граница целевой твёрдости. 0 = без ограничения.");
    filterRow->Add(hardFrom_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "-"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);

    hardTo_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                             wxDefaultPosition, wxSize(70, -1),
                             wxSP_ARROW_KEYS, 0, 70, 0);
    hardTo_->SetToolTip("Верхняя граница целевой твёрдости. 0 = без ограничения.");
    filterRow->Add(hardTo_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(filterRow, 0, wxEXPAND | wxALL, 8);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Название",   wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Материал",   wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("HRC",        wxLIST_FORMAT_CENTER, 60);
    list_->AppendColumn("Толщ.",      wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Операции",   wxLIST_FORMAT_LEFT, 400);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_    = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_   = new wxButton(this, wxID_ANY, "Изменить");
    btnCopy_   = new wxButton(this, wxID_ANY, "Копировать");
    btnRemove_ = new wxButton(this, wxID_ANY, "Удалить");
    btnLoad_   = new wxButton(this, wxID_ANY, "Загрузить карту");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    if (exportMode_) {
        btnAdd_->Hide();
        btnEdit_->Hide();
        btnCopy_->Hide();
        btnRemove_->Hide();
        btnLoad_->Hide();
    }

    btnCopy_->SetToolTip("Создать копию выбранной карты: удобно для похожих деталей. "
                         "Имя получит суффикс «_копия».");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnCopy_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 6);

    if (!exportMode_) {
        btnPrint_ = new wxButton(this, wxID_ANY, "Печать...");
        btnPrint_->SetToolTip("Предпросмотр, печать и сохранение в PDF выбранной карты.");
        h->Add(btnPrint_, 0, wxRIGHT, 6);
    }

    h->AddStretchSpacer();

    if (!exportMode_) {
        // Загрузка карты целиком: операция 1 -> программа 1 и так далее
        h->Add(new wxStaticText(this, wxID_ANY, "Устройство:"),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
        furnaceChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& d : furnaces_)
            furnaceChoice_->Append(wxString::FromUTF8(d.name));
        if (!furnaces_.empty()) furnaceChoice_->SetSelection(0);
        h->Add(furnaceChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

        h->Add(btnLoad_,   0, wxRIGHT, 20);
    } else {
        btnExport_ = new wxButton(this, wxID_ANY, "Экспорт...");
        btnExport_->SetToolTip("Выгрузить в ZIP-архив карты, которые сейчас видны "
                               "в списке (с учётом фильтров).");
        h->Add(btnExport_, 0, wxRIGHT, 20);
    }
    h->Add(btnClose_,  0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &RouteDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onCopy,    this, btnCopy_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onLoadRoute, this, btnLoad_->GetId());
    if (btnExport_)
        Bind(wxEVT_BUTTON, &RouteDialog::onExport, this, btnExport_->GetId());
    if (btnPrint_)
        Bind(wxEVT_BUTTON, &RouteDialog::onPrint, this, btnPrint_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &RouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &RouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &RouteDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &RouteDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_TEXT,   &RouteDialog::onFilterText,    this, nameFilter_->GetId());
    Bind(wxEVT_CHOICE, &RouteDialog::onFilterChanged, this, materialFilter_->GetId());
    Bind(wxEVT_SPINCTRL, &RouteDialog::onFilterChanged, this, hardFrom_->GetId());
    Bind(wxEVT_SPINCTRL, &RouteDialog::onFilterChanged, this, hardTo_->GetId());

    updateButtons();
}

void RouteDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить технологические карты:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applyFilters();
    applySort();
    fillList();
    updateButtons();
}

void RouteDialog::applyFilters() {
    filtered_.clear();

    const wxString namePattern = nameFilter_->GetValue().Trim().Trim(false).Lower();

    const int matSel = materialFilter_->GetSelection();
    const int matId = (matSel > 0 && matSel <= static_cast<int>(visibleMaterials_.size()))
                      ? visibleMaterials_[matSel - 1].id : 0;

    const int hardFrom = hardFrom_->GetValue();
    const int hardTo   = hardTo_->GetValue();

    for (const auto& r : items_) {
        if (matId > 0 && r.material_id != matId) continue;

        if (!namePattern.IsEmpty()) {
            const wxString rn = wxString::FromUTF8(r.name).Lower();
            if (rn.Find(namePattern) == wxNOT_FOUND) continue;
        }

        // Границы твёрдости: 0 = без ограничения.
        // Карты без целевой твёрдости (0) при заданном диапазоне не показываем -
        // они заведомо не попадают в диапазон.
        if (hardFrom > 0 || hardTo > 0) {
            if (r.hard_target <= 0) continue;
            if (hardFrom > 0 && r.hard_target < hardFrom) continue;
            if (hardTo   > 0 && r.hard_target > hardTo)   continue;
        }

        filtered_.push_back(r);
    }
}

void RouteDialog::applySort() {
    std::sort(filtered_.begin(), filtered_.end(), [this](const Route& a, const Route& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.name.compare(b.name); break;
        case 1: cmp = a.material_name.compare(b.material_name); break;
        case 2: cmp = (a.hard_target < b.hard_target) ? -1
                      : (a.hard_target > b.hard_target ? 1 : 0); break;
        case 3: cmp = (a.thickness < b.thickness) ? -1
                      : (a.thickness > b.thickness ? 1 : 0); break;
        case 4: cmp = a.mode1_name.compare(b.mode1_name);
                if (cmp == 0) cmp = a.mode2_name.compare(b.mode2_name);
                if (cmp == 0) cmp = a.mode3_name.compare(b.mode3_name);
                break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void RouteDialog::fillList() {
    list_->DeleteAllItems();

    long i = 0;
    for (const auto& r : filtered_) {
        long row = list_->InsertItem(i, wxString::FromUTF8(r.name));
        list_->SetItem(row, 1, wxString::FromUTF8(r.material_name));
        list_->SetItem(row, 2, wxString::Format("%d", r.hard_target));
        list_->SetItem(row, 3, r.thickness > 0.0
                              ? wxString::Format("%.1f", r.thickness) : wxString("-"));

        // Собираем строку операций
        wxString ops;
        const wxString modeNames[3] = {
            wxString::FromUTF8(r.mode1_name),
            wxString::FromUTF8(r.mode2_name),
            wxString::FromUTF8(r.mode3_name)
        };
        const wxString partNames[3] = {
            wxString::FromUTF8(r.part1_name),
            wxString::FromUTF8(r.part2_name),
            wxString::FromUTF8(r.part3_name)
        };
        for (int k = 0; k < 3; ++k) {
            if (modeNames[k].IsEmpty()) continue;
            if (!ops.IsEmpty()) ops += " -> ";
            ops += modeNames[k];
            if (!partNames[k].IsEmpty()) ops += " (" + partNames[k] + ")";
        }
        list_->SetItem(row, 4, ops);

        ++i;
    }
}

void RouteDialog::updateButtons() {
    Route* r = selectedRoute();
    btnEdit_->Enable(r != nullptr);
    btnCopy_->Enable(r != nullptr);
    btnRemove_->Enable(r != nullptr);

    // Загрузка карты: нужна выбранная карта и хотя бы одна включённая печь
    const bool canLoad = r != nullptr && devices_ != nullptr && !furnaces_.empty();
    if (btnLoad_) {
        btnLoad_->Enable(canLoad);
        if (devices_ == nullptr || furnaces_.empty()) {
            btnLoad_->SetToolTip(
                "Нет включённых устройств. Включите устройство в меню Настройки -> Устройства.");
        } else {
            btnLoad_->SetToolTip(
                "Записать все операции карты в прибор: операция 1 -> программа 1, "
                "операция 2 -> программа 2, операция 3 -> программа 3. "
                "Если операций меньше трёх, лишние программы прибора обнуляются.");
        }
    }
    if (btnExport_) btnExport_->Enable(!filtered_.empty());
    if (btnPrint_) btnPrint_->Enable(r != nullptr);
}

Route* RouteDialog::selectedRoute() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

int RouteDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return 0;
    return filtered_[sel].id;
}

// Выделить карту по id после перезагрузки списка и прокрутить к ней.
// Строки в list_ идут в том же порядке, что и filtered_, поэтому номер
// строки - это индекс в filtered_.
void RouteDialog::selectById(int id, bool focus) {
    long row = -1;
    if (id > 0) {
        for (size_t i = 0; i < filtered_.size(); ++i) {
            if (filtered_[i].id == id) { row = static_cast<long>(i); break; }
        }
    }

    // Старое выделение снимаем: строки могли сдвинуться или исчезнуть
    const long old = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (old >= 0 && old != row)
        list_->SetItemState(old, 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);

    if (row >= 0) {
        list_->SetItemState(row, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                            wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
        // EnsureVisible не двигает список, если строка уже видна:
        // откуда ушли - туда и вернулись.
        list_->EnsureVisible(row);
    }

    updateButtons();
    if (focus) list_->SetFocus();
}

void RouteDialog::onAdd(wxCommandEvent&) {
    Route r;
    EditRouteDialog dlg(this, r, true, parts_, materials_, modes_, cooling_, defaults_, defaultRoutes_, repo_, devices_, furnaces_, curves_, exclusions_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(r)) {
        wxMessageBox("Не удалось добавить карту:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    reloadList();
    // Выделяем только что созданную карту
    selectById(r.id, true);
}

void RouteDialog::onEdit(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) return;
    const int keepId = r->id;   // id при правке не меняется: по нему и вернёмся
    Route copy = *r;
    EditRouteDialog dlg(this, copy, false, parts_, materials_, modes_, cooling_, defaults_, defaultRoutes_, repo_, devices_, furnaces_, curves_, exclusions_);
    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    reloadList();
    // Возвращаемся на ту же строку: карта могла переименоваться, id тот же
    selectById(keepId, true);
}

void RouteDialog::onCopy(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) return;

    Route copy = *r;
    copy.id = 0;
    // Суффикс берём через wxString: строки в exe — CP1251, а name хранится в UTF-8
    copy.name += wxString("_копия").utf8_string();
    copy.created_at.clear();
    copy.updated_at.clear();

    EditRouteDialog dlg(this, copy, true, parts_, materials_, modes_, cooling_,
                        defaults_, defaultRoutes_, repo_, devices_, furnaces_, curves_, exclusions_);
    if (dlg.ShowModal() != wxID_OK) return;

    if (!repo_.insert(copy)) {
        wxMessageBox("Не удалось создать копию:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartCopied,
        wxString::Format("Карта '%s' (копия '%s')",
            wxString::FromUTF8(r->name), wxString::FromUTF8(copy.name)));
    reloadList();
    // Выделяем копию: обычно её и правят следом
    selectById(copy.id, true);
}

void RouteDialog::onRemove(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) return;

    // Соседняя строка: её выделим после удаления (следующую, а если удалили
    // последнюю - предыдущую), чтобы не потерять место в списке.
    const long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    int neighborId = 0;
    if (sel >= 0) {
        if (sel + 1 < static_cast<long>(filtered_.size()))
            neighborId = filtered_[sel + 1].id;
        else if (sel > 0)
            neighborId = filtered_[sel - 1].id;
    }

    int answer = wxMessageBox(
        wxString::Format("Удалить карту \"%s\"?", wxString::FromUTF8(r->name)),
        "Удаление карты", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (answer != wxYES) return;

    if (!repo_.remove(r->id)) {
        wxMessageBox("Не удалось удалить карту:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    reloadList();
    selectById(neighborId, true);
}

void RouteDialog::onLoadRoute(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) {
        wxMessageBox("Выберите карту.", "Загрузка карты",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!devices_ || furnaces_.empty()) return;

    const int sel = furnaceChoice_->GetSelection();
    if (sel == wxNOT_FOUND || sel >= static_cast<int>(furnaces_.size())) {
        wxMessageBox("Выберите устройство.", "Загрузка карты",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }

    // Операция i -> программа i+1; пустая операция обнуляет программу
    const int partIds[3] = { r->part1_id, r->part2_id, r->part3_id };

    int sent = 0, cleared = 0;
    sendRouteToFurnace(this, devices_, furnaces_[sel], parts_, partIds,
                       wxString::FromUTF8(r->name), "Загрузка карты", sent, cleared);
}

void RouteDialog::onExport(wxCommandEvent&) {
    if (filtered_.empty()) {
        wxMessageBox("Фильтр не выбрал ни одной карты — выгружать нечего.",
                     "Экспорт технологических карт", wxOK | wxICON_INFORMATION, this);
        return;
    }

    const wxString defName = wxString::Format("Карты_%s.zip",
        wxDateTime::Now().Format("%Y-%m-%d"));
    wxFileDialog dlg(this, "Экспорт технологических карт", wxEmptyString, defName,
                     "Архив карт (*.zip)|*.zip",
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;

    wxString path = dlg.GetPath();
    if (!path.Lower().EndsWith(".zip")) path += ".zip";

    wxBusyCursor busy;
    RouteExporter exporter;
    RouteExportReport rep;
    if (!exporter.run(path.utf8_string(), filtered_, parts_, rep)) {
        wxMessageBox("Не удалось сохранить архив:\n" +
                         wxString::FromUTF8(exporter.lastError()),
                     "Экспорт технологических карт", wxOK | wxICON_ERROR, this);
        return;
    }

    wxMessageBox(wxString::Format("Выгружено карт: %d\n\nФайл:\n%s",
                                  rep.routes, path),
                 "Экспорт технологических карт", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ExportRoutes,
        wxString::Format("Экспорт технологических карт: %s (%d карт)",
                         path, rep.routes));
    Logger::info(wxString::Format(
        "Экспорт технологических карт: %s, карт %d",
        path, rep.routes).ToStdString());
}

void RouteDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void RouteDialog::onPrint(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) {
        wxMessageBox("Выберите технологическую карту.", "Печать карты",
                     wxOK | wxICON_WARNING, this);
        return;
    }
    PrintForms::Document doc = PrintForms::buildRoute(*r, parts_, materials_);
    showPrintPreview(this, doc);
}

void RouteDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void RouteDialog::onFilterText(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilters();
    applySort();
    fillList();
    // Фокус оставляем в поле фильтра: оператор продолжает печатать
    selectById(keepId, false);
}

void RouteDialog::onFilterChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilters();
    applySort();
    fillList();
    selectById(keepId, false);
}

void RouteDialog::onColumnClick(wxListEvent& event) {
    const int keepId = selectedId();
    const int col = event.GetColumn();
    if (col == sortColumn_) sortAsc_ = !sortAsc_;
    else { sortColumn_ = col; sortAsc_ = true; }

    applySort();
    fillList();
    selectById(keepId, false);
}

void RouteDialog::onItemActivated(wxListEvent&) {
    if (exportMode_) return;   // в режиме экспорта правка не открывается
    wxCommandEvent dummy;
    onEdit(dummy);
}
