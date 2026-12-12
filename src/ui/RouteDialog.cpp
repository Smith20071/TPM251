#include "ui/RouteDialog.h"
#include "ui/PartDialog.h"
#include "ui/SelectDefaultRouteDialog.h"
#include "services/EventLog.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>

// ============================================================
//  Вспомогательный диалог: редактирование одной карты
// ============================================================
namespace {

class EditRouteDialog : public wxDialog {
public:
    EditRouteDialog(wxWindow* parent, Route& r, bool isNew,
                    PartRepository& parts,
                    MaterialRepository& materials,
                    ModeRepository& modes,
                    CoolingRepository& cooling,
                    DefaultRepository& defaults,
                    DefaultRouteRepository& defaultRoutes,
                    RouteRepository& routeRepo)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новая карта" : "Редактирование карты",
                   wxDefaultPosition, wxSize(900, 700),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , r_(r)
        , parts_(parts)
        , materials_(materials)
        , modes_(modes)
        , cooling_(cooling)
        , defaults_(defaults)
        , defaultRoutes_(defaultRoutes)
        , routeRepo_(routeRepo)
    {
        materials.listVisible(materials_list_);
        modes.listVisible(modes_list_);

        // Копируем скелет и рецепты из r_
        modeIds_[0] = r.mode1_id;
        modeIds_[1] = r.mode2_id;
        modeIds_[2] = r.mode3_id;
        partIds_[0] = r.part1_id;
        partIds_[1] = r.part2_id;
        partIds_[2] = r.part3_id;

        createControls();
        fillFromRoute(r_);
        CentreOnParent();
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

        // Таблица операций
        opsList_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 150),
                                  wxLC_REPORT | wxLC_SINGLE_SEL);
        opsList_->AppendColumn("№",        wxLIST_FORMAT_RIGHT, 40);
        opsList_->AppendColumn("Режим",    wxLIST_FORMAT_LEFT, 200);
        opsList_->AppendColumn("Рецепт",   wxLIST_FORMAT_LEFT, 300);
        opsList_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 250);

        box->Add(opsList_, 1, wxEXPAND | wxALL, 6);

        // Кнопки под таблицей
        wxBoxSizer* opsButtons = new wxBoxSizer(wxHORIZONTAL);
        btnAddOp_     = new wxButton(this, wxID_ANY, "Добавить");
        btnDeleteOp_  = new wxButton(this, wxID_ANY, "Удалить");
        btnFromCatalog_ = new wxButton(this, wxID_ANY, "Справочник");

        btnAddOp_->SetToolTip("Добавить новую операцию (с выбором режима).");
        btnDeleteOp_->SetToolTip("Удалить выбранную операцию.");
        btnFromCatalog_->SetToolTip("Подобрать карту из справочника (default_routes).");

        opsButtons->Add(btnAddOp_,        0, wxRIGHT, 6);
        opsButtons->Add(btnDeleteOp_,     0, wxRIGHT, 6);
        opsButtons->AddStretchSpacer();
        opsButtons->Add(btnFromCatalog_,  0);

        box->Add(opsButtons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        v->Add(box, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

        // --- Примечание карты ---
        wxStaticBoxSizer* noteBox = new wxStaticBoxSizer(wxVERTICAL, this, "Примечание карты");
        notesCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                    wxDefaultPosition, wxSize(-1, 80),
                                    wxTE_MULTILINE | wxTE_RICH2);
        noteBox->Add(notesCtrl_, 1, wxEXPAND | wxALL, 6);
        v->Add(noteBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Кнопки OK / Cancel ---
        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
        SetSizer(v);

        // --- События ---
        Bind(wxEVT_BUTTON, &EditRouteDialog::onOk,        this, wxID_OK);
        Bind(wxEVT_BUTTON, &EditRouteDialog::onAddOp,     this, btnAddOp_->GetId());
        Bind(wxEVT_BUTTON, &EditRouteDialog::onDeleteOp,  this, btnDeleteOp_->GetId());
        Bind(wxEVT_BUTTON, &EditRouteDialog::onFromCatalog, this, btnFromCatalog_->GetId());
        Bind(wxEVT_LIST_ITEM_ACTIVATED, &EditRouteDialog::onOpActivated, this, opsList_->GetId());

        nameCtrl_->SetFocus();
    }

    void fillFromRoute(const Route& r) {
        nameCtrl_->SetValue(wxString::FromUTF8(r.name));
        notesCtrl_->SetValue(wxString::FromUTF8(r.notes));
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
        opsList_->DeleteAllItems();

        long row = 0;
        for (int i = 0; i < 3; ++i) {
            if (modeIds_[i] == 0) continue;

            wxString modeName = "(режим не найден)";
            for (const auto& m : modes_list_)
                if (m.id == modeIds_[i]) { modeName = wxString::FromUTF8(m.name); break; }

            wxString partName = "(не заполнено)";
            if (partIds_[i] > 0) {
                Part p;
                if (parts_.getById(partIds_[i], p))
                    partName = wxString::FromUTF8(p.name);
                else
                    partName = "(рецепт не найден)";
            }

            long id = opsList_->InsertItem(row, wxString::Format("%d", row + 1));
            opsList_->SetItem(id, 1, modeName);
            opsList_->SetItem(id, 2, partName);
            opsList_->SetItem(id, 3, "");
            ++row;
        }
    }

    void onAddOp(wxCommandEvent&) {
        // Найти первый свободный слот
        int freeIdx = -1;
        for (int i = 0; i < 3; ++i) {
            if (modeIds_[i] == 0) { freeIdx = i; break; }
        }
        if (freeIdx < 0) {
            wxMessageBox("Все 3 операции уже заполнены.", "Добавление",
                         wxOK | wxICON_INFORMATION, this);
            return;
        }

        // Выбор режима
        wxArrayString modeNames;
        for (const auto& m : modes_list_)
            modeNames.Add(wxString::FromUTF8(m.name));

        int sel = wxGetSingleChoiceIndex("Выберите режим для новой операции:",
                                         "Добавление операции", modeNames, this);
        if (sel < 0) return;

        modeIds_[freeIdx] = modes_list_[sel].id;
        partIds_[freeIdx] = 0;
        refreshOpsList();
    }

    void onDeleteOp(wxCommandEvent&) {
        long sel = opsList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
        if (sel < 0) return;

        // Найти реальный индекс в массиве (по позиции в списке)
        int realIdx = -1;
        int visible = 0;
        for (int i = 0; i < 3; ++i) {
            if (modeIds_[i] == 0) continue;
            if (visible == sel) { realIdx = i; break; }
            ++visible;
        }
        if (realIdx < 0) return;

        // Сдвигаем остальные влево
        for (int i = realIdx; i < 2; ++i) {
            modeIds_[i] = modeIds_[i + 1];
            partIds_[i] = partIds_[i + 1];
        }
        modeIds_[2] = 0;
        partIds_[2] = 0;

        refreshOpsList();
    }

    void onFromCatalog(wxCommandEvent&) {
        int matSel = materialChoice_->GetSelection();
        if (matSel == wxNOT_FOUND) {
            wxMessageBox("Сначала выберите материал.", "Подбор из справочника",
                         wxOK | wxICON_INFORMATION, this);
            return;
        }
        int matId = materials_list_[matSel].id;
        int target = hardTargetCtrl_->GetValue();

        SelectDefaultRouteDialog dlg(this, defaultRoutes_, matId, target);
        if (dlg.ShowModal() != wxID_OK) return;

        const DefaultRoute& dr = dlg.selectedRoute();

        // Скелет: из default_route.op1/op2/op3 -> defaults.mode_id
        modeIds_[0] = 0; modeIds_[1] = 0; modeIds_[2] = 0;
        partIds_[0] = 0; partIds_[1] = 0; partIds_[2] = 0;

        int opIds[3] = { dr.op1_id, dr.op2_id, dr.op3_id };
        for (int i = 0; i < 3; ++i) {
            if (opIds[i] <= 0) continue;
            Default d;
            if (findDefaultById(opIds[i], d)) {
                modeIds_[i] = d.mode_id;
            }
        }

        refreshOpsList();
    }

    bool findDefaultById(int id, Default& out) {
        // Простой поиск через репозиторий defaults
        return defaults_.getById(id, out);
    }

    void onOpActivated(wxListEvent& event) {
        long sel = event.GetIndex();
        if (sel < 0) return;

        // Найти реальный индекс
        int realIdx = -1;
        int visible = 0;
        for (int i = 0; i < 3; ++i) {
            if (modeIds_[i] == 0) continue;
            if (visible == sel) { realIdx = i; break; }
            ++visible;
        }
        if (realIdx < 0) return;

        // Открыть PartDialog с фильтром: mode, material, hardness, thickness
        int matSel = materialChoice_->GetSelection();
        int matId = (matSel != wxNOT_FOUND && matSel < static_cast<int>(materials_list_.size()))
                    ? materials_list_[matSel].id : 0;

        PartDialog dlg(this, parts_, materials_, modes_, cooling_, defaults_,
                       false, realIdx + 1, matId, modeIds_[realIdx]);
        if (dlg.ShowModal() != wxID_OK) return;

        partIds_[realIdx] = dlg.selectedPart().id;
        refreshOpsList();
    }

    bool collectToRoute() {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название карты не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return false;
        }

        int matSel = materialChoice_->GetSelection();
        if (matSel == wxNOT_FOUND) {
            wxMessageBox("Выберите материал.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }

        r_.name        = name.utf8_string();
        r_.material_id = materials_list_[matSel].id;
        r_.hard_target = hardTargetCtrl_->GetValue();
        r_.thickness   = thicknessCtrl_->GetValue();
        r_.mode1_id    = modeIds_[0];
        r_.mode2_id    = modeIds_[1];
        r_.mode3_id    = modeIds_[2];
        r_.part1_id    = partIds_[0];
        r_.part2_id    = partIds_[1];
        r_.part3_id    = partIds_[2];
        r_.notes       = notesCtrl_->GetValue().utf8_string();

        if (modeIds_[0] == 0 && modeIds_[1] == 0 && modeIds_[2] == 0) {
            wxMessageBox("Нужна хотя бы одна операция.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            return false;
        }

        return true;
    }

    void onOk(wxCommandEvent&) {
        if (!collectToRoute()) return;

        // Предупреждение, если не все операции заполнены рецептами
        bool allFilled = true;
        for (int i = 0; i < 3; ++i) {
            if (modeIds_[i] > 0 && partIds_[i] == 0) { allFilled = false; break; }
        }
        if (!allFilled) {
            int r = wxMessageBox(
                "Не все операции заполнены рецептами.\n"
                "Карта будет сохранена как черновик. Продолжить?",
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

    int modeIds_[3] = {0, 0, 0};
    int partIds_[3] = {0, 0, 0};

    wxTextCtrl*       nameCtrl_;
    wxChoice*         materialChoice_;
    wxSpinCtrl*       hardTargetCtrl_;
    wxSpinCtrlDouble* thicknessCtrl_;
    wxListCtrl*       opsList_;
    wxButton*         btnAddOp_;
    wxButton*         btnDeleteOp_;
    wxButton*         btnFromCatalog_;
    wxTextCtrl*       notesCtrl_;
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
                         DefaultRouteRepository& defaultRoutes)
    : wxDialog(parent, wxID_ANY, "Карты маршрутов (фактические)",
               wxDefaultPosition, wxSize(1000, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , parts_(parts)
    , materials_(materials)
    , modes_(modes)
    , cooling_(cooling)
    , defaults_(defaults)
    , defaultRoutes_(defaultRoutes)
{
    createControls();
    reloadList();
}

void RouteDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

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
    btnRemove_ = new wxButton(this, wxID_ANY, "Удалить");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,  0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &RouteDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &RouteDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &RouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &RouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &RouteDialog::onItemActivated,    this, list_->GetId());

    updateButtons();
}

void RouteDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить карты:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    list_->DeleteAllItems();
    long i = 0;
    for (const auto& r : items_) {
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
    updateButtons();
}

void RouteDialog::updateButtons() {
    Route* r = selectedRoute();
    btnEdit_->Enable(r != nullptr);
    btnRemove_->Enable(r != nullptr);
}

Route* RouteDialog::selectedRoute() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

void RouteDialog::onAdd(wxCommandEvent&) {
    Route r;
    EditRouteDialog dlg(this, r, true, parts_, materials_, modes_, cooling_, defaults_, defaultRoutes_, repo_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(r)) {
        wxMessageBox("Не удалось добавить карту:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    reloadList();
}

void RouteDialog::onEdit(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) return;
    Route copy = *r;
    EditRouteDialog dlg(this, copy, false, parts_, materials_, modes_, cooling_, defaults_, defaultRoutes_, repo_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    reloadList();
}

void RouteDialog::onRemove(wxCommandEvent&) {
    Route* r = selectedRoute();
    if (!r) return;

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
}

void RouteDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void RouteDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void RouteDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onEdit(dummy);
}