#include "ui/DefaultRouteDialog.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: одна справочная карта.
//  canEdit = false — режим просмотра: поля только для чтения,
//  внизу одна кнопка «Закрыть».
// ============================================================
namespace {

class EditDefaultRouteDialog : public wxDialog {
public:
    EditDefaultRouteDialog(wxWindow* parent, DefaultRoute& r, bool isNew,
                           const std::vector<Material>& materials,
                           const std::vector<Default>& defaults,
                           bool canEdit)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый шаблон тех. карты"
                         : (canEdit ? "Шаблон тех. карты"
                                    : "Шаблон тех. карты (просмотр)"),
                   wxDefaultPosition, wxSize(760, 660),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , r_(r)
        , materials_(materials)
        , defaults_(defaults)
        , canEdit_(canEdit)
    {
        createControls();
        fillFromRoute(r_);
        WindowState::attach(this, "dlg.edit_default_route",
                            wxSize(760, 660), wxSize(640, 520));
        HelpManager::bindF1(this, "default_routes");
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* grid = new wxFlexGridSizer(7, 2, 8, 8);
        grid->AddGrowableCol(1, 1);

        grid->Add(new wxStaticText(this, wxID_ANY, "Название:"),
                  0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY);
        nameCtrl_->SetToolTip("Например: «Закалка + низкий отпуск». "
                              "В пределах одной марки название не повторяется.");
        grid->Add(nameCtrl_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                  0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        materialChoice_->SetToolTip("Марка, для которой эта карта предлагается "
                                    "в диалоге «Подобрать».");
        grid->Add(materialChoice_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Твёрдость от, HRC:"),
                  0, wxALIGN_CENTER_VERTICAL);
        hardMin_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                  wxDefaultPosition, wxDefaultSize,
                                  wxSP_ARROW_KEYS, 0, 70, 0);
        hardMin_->SetToolTip("Ожидаемая твёрдость после последней операции. "
                             "0 в обоих полях = не нормируется.");
        grid->Add(hardMin_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Твёрдость до, HRC:"),
                  0, wxALIGN_CENTER_VERTICAL);
        hardMax_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                  wxDefaultPosition, wxDefaultSize,
                                  wxSP_ARROW_KEYS, 0, 70, 0);
        grid->Add(hardMax_, 0);

        const char* opLabels[3] = { "Операция 1:", "Операция 2:", "Операция 3:" };
        for (int k = 0; k < 3; ++k) {
            grid->Add(new wxStaticText(this, wxID_ANY, opLabels[k]),
                      0, wxALIGN_CENTER_VERTICAL);
            opChoice_[k] = new wxChoice(this, wxID_ANY);
            grid->Add(opChoice_[k], 1, wxEXPAND);
        }

        opChoice_[0]->SetToolTip("Шаг 1 карты: шаблон операции из «Шаблонов рецептов». "
                                 "Обязателен.");
        opChoice_[1]->SetToolTip("Шаг 2 карты. «(нет)» — карта из одной операции.");
        opChoice_[2]->SetToolTip("Шаг 3 карты. «(нет)» — карта из двух операций.");

        v->Add(grid, 0, wxEXPAND | wxALL, 12);

        // Предупреждение (не запрет): операции могут остаться от прежнего материала
        warnLabel_ = new wxStaticText(this, wxID_ANY, "");
        warnLabel_->SetForegroundColour(wxColour(180, 0, 0));
        v->Add(warnLabel_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

        wxStaticBoxSizer* purposeBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Назначение");
        purposeCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                      wxDefaultPosition, wxSize(-1, 70),
                                      wxTE_MULTILINE);
        purposeCtrl_->SetToolTip("Зачем эта карта: для каких деталей, какая твёрдость "
                                 "после каждой операции. Видно в «Подобрать».");
        purposeBox->Add(purposeCtrl_, 1, wxEXPAND | wxALL, 6);
        v->Add(purposeBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        wxStaticBoxSizer* noteBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Примечание");
        notesField_ = new NotesField(this, wxSize(-1, 120));
        noteBox->Add(notesField_, 1, wxEXPAND | wxALL, 6);
        v->Add(noteBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        if (canEdit_) {
            v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
                   wxEXPAND | wxALL, 8);
            Bind(wxEVT_BUTTON, &EditDefaultRouteDialog::onOk, this, wxID_OK);
            Bind(wxEVT_CHOICE, &EditDefaultRouteDialog::onMaterialChanged,
                 this, materialChoice_->GetId());
            nameCtrl_->SetFocus();
        } else {
            wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
            h->AddStretchSpacer();
            wxButton* close = new wxButton(this, wxID_CANCEL, "Закрыть");
            h->Add(close, 0);
            v->Add(h, 0, wxEXPAND | wxALL, 8);

            // Просмотр: текст можно выделить и скопировать, менять нельзя
            nameCtrl_->SetEditable(false);
            purposeCtrl_->SetEditable(false);
            notesField_->setReadOnly(true);
            materialChoice_->Enable(false);
            hardMin_->Enable(false);
            hardMax_->Enable(false);
            for (int k = 0; k < 3; ++k) opChoice_[k]->Enable(false);
        }

        SetSizer(v);
    }

    // ---------------- данные ----------------
    int currentMaterialId() const {
        const int sel = materialChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(materials_.size())) return 0;
        return materials_[sel].id;
    }

    int currentOpId(int k) const {
        if (k < 0 || k > 2) return 0;
        const int sel = opChoice_[k]->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(opIds_[k].size())) return 0;
        return opIds_[k][sel];
    }

    void fillFromRoute(const DefaultRoute& r) {
        nameCtrl_->SetValue(wxString::FromUTF8(r.name));
        purposeCtrl_->SetValue(wxString::FromUTF8(r.purpose));
        notesField_->setNote(wxString::FromUTF8(r.notes));
        hardMin_->SetValue(r.hard_min);
        hardMax_->SetValue(r.hard_max);

        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == r.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        rebuildOps(r.op1_id, r.op2_id, r.op3_id);
    }

    void onMaterialChanged(wxCommandEvent&) {
        // Ничего не сбрасываем: прежние операции остаются, но с пометкой
        rebuildOps(currentOpId(0), currentOpId(1), currentOpId(2));
    }

    // Списки операций — только шаблоны выбранного материала.
    // Уже выбранную операцию другого материала не теряем: показываем
    // с пометкой «(другой материал)» и предупреждаем.
    void rebuildOps(int op1, int op2, int op3) {
        const int want[3] = { op1, op2, op3 };
        const int matId = currentMaterialId();
        bool foreign = false;

        for (int k = 0; k < 3; ++k) {
            wxChoice* ch = opChoice_[k];
            ch->Clear();
            opIds_[k].clear();

            if (k > 0) {
                ch->Append("(нет)");
                opIds_[k].push_back(0);
            }

            for (const auto& d : defaults_) {
                if (d.material_id != matId) continue;
                ch->Append(wxString::FromUTF8(d.name));
                opIds_[k].push_back(d.id);
            }

            if (want[k] > 0) {
                bool present = false;
                for (int id : opIds_[k])
                    if (id == want[k]) { present = true; break; }

                if (!present) {
                    for (const auto& d : defaults_) {
                        if (d.id != want[k]) continue;
                        ch->Append(wxString::FromUTF8(d.name) + " (другой материал)");
                        opIds_[k].push_back(d.id);
                        foreign = true;
                        break;
                    }
                }
            }

            // Восстановить выбор: по сохранённому id, иначе пусто/(нет)
            if (want[k] > 0) {
                for (size_t i = 0; i < opIds_[k].size(); ++i)
                    if (opIds_[k][i] == want[k]) {
                        ch->SetSelection(static_cast<int>(i));
                        break;
                    }
            } else if (k > 0) {
                ch->SetSelection(0);
            }
        }

        warnLabel_->SetLabel(foreign
            ? "Проверьте операции: часть шаблонов относится к другому материалу."
            : "");
        Layout();
    }

    void onOk(wxCommandEvent&) {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название карты не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return;
        }

        const int matId = currentMaterialId();
        if (matId == 0) {
            wxMessageBox("Выберите материал.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            materialChoice_->SetFocus();
            return;
        }

        const int op1 = currentOpId(0);
        if (op1 <= 0) {
            wxMessageBox("Выберите первую операцию: карта без неё бессмысленна.",
                         "Ошибка", wxOK | wxICON_WARNING, this);
            opChoice_[0]->SetFocus();
            return;
        }

        int hmin = hardMin_->GetValue();
        int hmax = hardMax_->GetValue();
        if (hmin > 0 && hmax > 0 && hmin > hmax) {
            const int answer = wxMessageBox(
                wxString::Format("Твёрдость «от» (%d) больше, чем «до» (%d).\n"
                                 "Поменять местами?", hmin, hmax),
                "Твёрдость", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
            if (answer != wxYES) return;
            std::swap(hmin, hmax);
            hardMin_->SetValue(hmin);
            hardMax_->SetValue(hmax);
        }

        r_.name        = name.utf8_string();
        r_.material_id = matId;
        r_.hard_min    = hmin;
        r_.hard_max    = hmax;
        r_.op1_id      = op1;
        r_.op2_id      = currentOpId(1);
        r_.op3_id      = currentOpId(2);
        r_.purpose     = purposeCtrl_->GetValue().utf8_string();
        r_.notes       = notesField_->note().utf8_string();

        EndModal(wxID_OK);
    }

    DefaultRoute&              r_;
    const std::vector<Material>& materials_;
    const std::vector<Default>&  defaults_;
    bool                       canEdit_;

    wxTextCtrl*   nameCtrl_ = nullptr;
    wxChoice*     materialChoice_ = nullptr;
    wxSpinCtrl*   hardMin_ = nullptr;
    wxSpinCtrl*   hardMax_ = nullptr;
    wxChoice*     opChoice_[3] = { nullptr, nullptr, nullptr };
    std::vector<int> opIds_[3];
    wxStaticText* warnLabel_ = nullptr;
    wxTextCtrl*   purposeCtrl_ = nullptr;
    NotesField*   notesField_ = nullptr;
};

} // namespace

// ============================================================
//  DefaultRouteDialog
// ============================================================
DefaultRouteDialog::DefaultRouteDialog(wxWindow* parent,
                                       DefaultRouteRepository& repo,
                                       DefaultRepository&      defaults,
                                       MaterialRepository&     materials,
                                       bool canEdit)
    : wxDialog(parent, wxID_ANY, "Шаблон тех. карт",
               wxDefaultPosition, wxSize(1100, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , defaults_(defaults)
    , materials_(materials)
    , canEdit_(canEdit)
{
    materials.listVisible(visibleMaterials_);
    if (!defaults.listAll(allDefaults_)) {
        wxMessageBox("Не удалось загрузить шаблоны операций:\n" +
                     wxString::FromUTF8(defaults.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        allDefaults_.clear();
    }

    createControls();
    reloadList();
    WindowState::attach(this, "dlg.default_routes",
                        wxSize(1100, 600), wxSize(760, 420));
    HelpManager::bindF1(this, "default_routes");
}

void DefaultRouteDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Поиск и фильтры ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Поиск:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    searchCtrl_ = new wxTextCtrl(this, wxID_ANY);
    searchCtrl_->SetToolTip("Поиск по подстроке: название, назначение, примечание и операции.");
    filterRow->Add(searchCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    materialFilter_ = new wxChoice(this, wxID_ANY);
    materialFilter_->Append("Все");
    for (const auto& m : visibleMaterials_)
        materialFilter_->Append(wxString::FromUTF8(m.name));
    materialFilter_->SetSelection(0);
    filterRow->Add(materialFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

    // Уникальные режимы операций из шаблонов
    for (const auto& d : allDefaults_) {
        if (d.mode_name.empty()) continue;
        if (std::find(filterModeNames_.begin(), filterModeNames_.end(), d.mode_name) ==
            filterModeNames_.end())
            filterModeNames_.push_back(d.mode_name);
    }
    std::sort(filterModeNames_.begin(), filterModeNames_.end());

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    modeFilter_ = new wxChoice(this, wxID_ANY);
    modeFilter_->Append("Все");
    for (const auto& n : filterModeNames_)
        modeFilter_->Append(wxString::FromUTF8(n));
    modeFilter_->SetSelection(0);
    filterRow->Add(modeFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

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

    v->Add(filterRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip(canEdit_
        ? "Шаблон тех. карт: маршруты для «Подобрать». "
          "Двойной клик — редактирование. Клик по заголовку — сортировка."
        : "Шаблон тех. карт: маршруты для «Подобрать». "
          "Двойной клик — просмотр. Клик по заголовку — сортировка.");
    list_->AppendColumn("Материал",        wxLIST_FORMAT_LEFT, 130);
    list_->AppendColumn("Название",        wxLIST_FORMAT_LEFT, 280);
    list_->AppendColumn("HRC",             wxLIST_FORMAT_CENTER, 70);
    list_->AppendColumn("Операции",        wxLIST_FORMAT_LEFT, 460);
    list_->AppendColumn("Скрыта",          wxLIST_FORMAT_CENTER, 70);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_     = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_    = new wxButton(this, wxID_ANY, "Изменить");
    btnCopy_    = new wxButton(this, wxID_ANY, "Копировать");
    btnHide_    = new wxButton(this, wxID_ANY, "Скрыть");
    btnRestore_ = new wxButton(this, wxID_ANY, "Восстановить");
    btnClose_   = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnAdd_->SetToolTip("Добавить шаблон тех. карты для выбранной марки.");
    btnEdit_->SetToolTip("Изменить выбранную карту.");
    btnCopy_->SetToolTip("Сделать копию карты: удобно для похожих маршрутов. "
                         "К имени добавится «(копия)».");
    btnHide_->SetToolTip("Убрать карту из «Подобрать» (данные сохранятся).");
    btnRestore_->SetToolTip("Вернуть скрытую карту в «Подобрать».");

    h->Add(btnAdd_,     0, wxRIGHT, 6);
    h->Add(btnEdit_,    0, wxRIGHT, 6);
    h->Add(btnCopy_,    0, wxRIGHT, 6);
    h->Add(btnHide_,    0, wxRIGHT, 6);
    h->Add(btnRestore_, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,   0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &DefaultRouteDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &DefaultRouteDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &DefaultRouteDialog::onCopy,    this, btnCopy_->GetId());
    Bind(wxEVT_BUTTON, &DefaultRouteDialog::onHide,    this, btnHide_->GetId());
    Bind(wxEVT_BUTTON, &DefaultRouteDialog::onRestore, this, btnRestore_->GetId());
    Bind(wxEVT_BUTTON, &DefaultRouteDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &DefaultRouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &DefaultRouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &DefaultRouteDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &DefaultRouteDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_TEXT,                 &DefaultRouteDialog::onSearchChanged,    this, searchCtrl_->GetId());
    Bind(wxEVT_CHOICE,               &DefaultRouteDialog::onFilterChanged,    this, materialFilter_->GetId());
    Bind(wxEVT_CHOICE,               &DefaultRouteDialog::onFilterChanged,    this, modeFilter_->GetId());
    Bind(wxEVT_SPINCTRL,             &DefaultRouteDialog::onFilterChanged,    this, hardFrom_->GetId());
    Bind(wxEVT_SPINCTRL,             &DefaultRouteDialog::onFilterChanged,    this, hardTo_->GetId());
    hardFrom_->Bind(wxEVT_TEXT, &DefaultRouteDialog::onFilterChanged, this);
    hardTo_->Bind(wxEVT_TEXT, &DefaultRouteDialog::onFilterChanged, this);

    if (!canEdit_) {
        const wxString tip = "Только администратор может менять справочники.";
        btnAdd_->SetToolTip(tip);
        btnEdit_->SetToolTip(tip);
        btnCopy_->SetToolTip(tip);
        btnHide_->SetToolTip(tip);
        btnRestore_->SetToolTip(tip);
    }

    updateButtons();
}

void DefaultRouteDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить шаблоны тех. карт:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applyFilter();
    applySort();
    fillList();
    updateButtons();
}

void DefaultRouteDialog::applyFilter() {
    filtered_.clear();
    const wxString pattern = searchCtrl_->GetValue().Trim().Trim(false).Lower();

    int matId = 0;
    const int msel = materialFilter_->GetSelection();
    if (msel > 0 && msel <= static_cast<int>(visibleMaterials_.size()))
        matId = visibleMaterials_[msel - 1].id;

    wxString modeName;
    const int nsel = modeFilter_->GetSelection();
    if (nsel > 0 && nsel <= static_cast<int>(filterModeNames_.size()))
        modeName = wxString::FromUTF8(filterModeNames_[nsel - 1]);

    const int hardFrom = hardFrom_ ? hardFrom_->GetValue() : 0;
    const int hardTo   = hardTo_ ? hardTo_->GetValue() : 0;

    auto opModeName = [this](int opId) -> wxString {
        if (opId <= 0) return wxEmptyString;
        for (const auto& d : allDefaults_)
            if (d.id == opId) return wxString::FromUTF8(d.mode_name);
        return wxEmptyString;
    };

    for (const auto& r : items_) {
        if (matId && r.material_id != matId) continue;

        if (!modeName.IsEmpty()) {
            bool match = false;
            const int opIds[3] = { r.op1_id, r.op2_id, r.op3_id };
            for (int k = 0; k < 3 && !match; ++k)
                if (opModeName(opIds[k]) == modeName) match = true;
            if (!match) continue;
        }

        if (hardFrom > 0 || hardTo > 0) {
            const int lo = r.hard_min > 0 ? r.hard_min : 0;
            const int hi = r.hard_max > 0 ? r.hard_max : 0;
            if (lo == 0 && hi == 0) continue;      // твёрдость не задана
            if (hardTo > 0 && lo > hardTo) continue;
            if (hardFrom > 0 && hi < hardFrom) continue;
        }

        if (!pattern.IsEmpty()) {
            const wxString hay = wxString::FromUTF8(r.name) + "\n" +
                                 wxString::FromUTF8(r.purpose) + "\n" +
                                 wxString::FromUTF8(r.notes) + "\n" +
                                 wxString::FromUTF8(r.op1_name) + "\n" +
                                 wxString::FromUTF8(r.op2_name) + "\n" +
                                 wxString::FromUTF8(r.op3_name);
            if (hay.Lower().Find(pattern) == wxNOT_FOUND) continue;
        }
        filtered_.push_back(r);
    }
}

void DefaultRouteDialog::applySort() {
    std::sort(filtered_.begin(), filtered_.end(),
              [this](const DefaultRoute& a, const DefaultRoute& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.material_name.compare(b.material_name); break;
        case 1: cmp = a.name.compare(b.name); break;
        case 2: {
            const int ma = a.hard_min + a.hard_max;
            const int mb = b.hard_min + b.hard_max;
            cmp = (ma < mb) ? -1 : (ma > mb ? 1 : 0);
            break;
        }
        case 3: {
            const std::string oa = a.op1_name + "\x1F" + a.op2_name + "\x1F" + a.op3_name;
            const std::string ob = b.op1_name + "\x1F" + b.op2_name + "\x1F" + b.op3_name;
            cmp = oa.compare(ob);
            break;
        }
        case 4: cmp = (a.hidden < b.hidden) ? -1 : (a.hidden > b.hidden ? 1 : 0); break;
        default: cmp = 0; break;
        }
        // Вторичные ключи — чтобы порядок был однозначным (имена карт
        // могут повторяться у разных марок)
        if (cmp == 0) cmp = a.material_name.compare(b.material_name);
        if (cmp == 0) cmp = a.name.compare(b.name);
        if (cmp == 0) {
            const int ka = a.hard_min + a.hard_max;
            const int kb = b.hard_min + b.hard_max;
            cmp = (ka < kb) ? -1 : (ka > kb ? 1 : 0);
        }
        if (cmp == 0) cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0);
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void DefaultRouteDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "Материал", "Название", "HRC", "Операции", "Скрыта" };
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
    for (const auto& r : filtered_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(r.material_name));
        list_->SetItem(id, 1, wxString::FromUTF8(r.name));

        list_->SetItem(id, 2, (r.hard_min > 0 || r.hard_max > 0)
                              ? wxString::Format("%d-%d", r.hard_min, r.hard_max)
                              : wxString("-"));

        wxString ops;
        const wxString opNames[3] = {
            wxString::FromUTF8(r.op1_name),
            wxString::FromUTF8(r.op2_name),
            wxString::FromUTF8(r.op3_name)
        };
        for (int k = 0; k < 3; ++k) {
            if (opNames[k].IsEmpty()) continue;
            if (!ops.IsEmpty()) ops += " -> ";
            ops += opNames[k];
        }
        list_->SetItem(id, 3, ops);

        list_->SetItem(id, 4, r.hidden ? "да" : "");
        if (r.hidden) list_->SetItemTextColour(id, wxColour(150, 150, 150));

        ++row;
    }
}

void DefaultRouteDialog::updateButtons() {
    DefaultRoute* r = selectedRoute();
    const bool has = (r != nullptr);

    btnAdd_->Enable(canEdit_);
    btnEdit_->Enable(canEdit_ && has);
    btnCopy_->Enable(canEdit_ && has);
    btnHide_->Enable(canEdit_ && has && !r->hidden);
    btnRestore_->Enable(canEdit_ && has && r->hidden);
}

DefaultRoute* DefaultRouteDialog::selectedRoute() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

int DefaultRouteDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return 0;
    return filtered_[sel].id;
}

// Выделить карту по id после перезагрузки списка и прокрутить к ней.
// Строки в list_ идут в том же порядке, что и filtered_.
void DefaultRouteDialog::selectById(int id, bool focus) {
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
        list_->EnsureVisible(row);
    }

    updateButtons();
    if (focus) list_->SetFocus();
}

// Имя материала по id — для сообщений журнала
static wxString partMaterialName(const std::vector<Material>& mats, int id) {
    for (const auto& m : mats)
        if (m.id == id) return wxString::FromUTF8(m.name);
    return wxString();
}

// Понятный текст ошибки вместо «UNIQUE constraint failed»
static wxString describeRouteError(const std::string& err) {
    if (err.find("UNIQUE") != std::string::npos)
        return "У этой марки уже есть карта с таким названием.\n"
               "Названия карт в пределах одной марки не повторяются - "
               "измените название.";
    return wxString::FromUTF8(err);
}

void DefaultRouteDialog::onAdd(wxCommandEvent&) {
    if (!canEdit_) return;

    DefaultRoute r;

    EditDefaultRouteDialog dlg(this, r, true, visibleMaterials_, allDefaults_, true);
    if (dlg.ShowModal() != wxID_OK) return;

    if (!repo_.insert(r)) {
        wxMessageBox("Не удалось добавить карту:\n" +
                     describeRouteError(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::DefaultRouteChanged,
        wxString::Format("Создана: ID %d '%s' (материал '%s')",
            r.id, wxString::FromUTF8(r.name),
            partMaterialName(visibleMaterials_, r.material_id)));

    reloadList();
    // Выделяем только что созданную карту
    selectById(r.id, true);
}

void DefaultRouteDialog::onEdit(wxCommandEvent&) {
    DefaultRoute* r = selectedRoute();
    if (!canEdit_ || !r) return;

    const int keepId = r->id;   // id при правке не меняется: по нему и вернёмся
    const DefaultRoute before = *r;
    DefaultRoute copy = *r;

    EditDefaultRouteDialog dlg(this, copy, false, visibleMaterials_, allDefaults_, true);
    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }

    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить карту:\n" +
                     describeRouteError(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    wxString ch;
    EventLog::diff("Название", before.name, copy.name, ch);
    if (before.material_id != copy.material_id)
        ch += wxString::Format("Материал: '%s' -> '%s'; ",
                               partMaterialName(visibleMaterials_, before.material_id),
                               partMaterialName(visibleMaterials_, copy.material_id));
    EventLog::diff("HRC от", before.hard_min, copy.hard_min, ch);
    EventLog::diff("HRC до", before.hard_max, copy.hard_max, ch);
    if (before.op1_id != copy.op1_id || before.op2_id != copy.op2_id ||
        before.op3_id != copy.op3_id)
        ch += "Операции; ";
    EventLog::diff("Назначение", before.purpose, copy.purpose, ch);
    EventLog::diff("Примечание", before.notes, copy.notes, ch);

    if (!ch.IsEmpty())
        EventLog::write(EventType::DefaultRouteChanged,
            wxString::Format("Изменена: ID %d '%s': %s", copy.id,
                             wxString::FromUTF8(copy.name), ch));

    reloadList();
    // Возвращаемся на ту же строку: карта могла переименоваться, id тот же
    selectById(keepId, true);
}

void DefaultRouteDialog::onCopy(wxCommandEvent&) {
    DefaultRoute* r = selectedRoute();
    if (!canEdit_ || !r) return;

    DefaultRoute copy = *r;
    copy.id = 0;
    // Суффикс через wxString: строки в exe — CP1251, в базе — UTF-8
    copy.name += wxString(" (копия)").utf8_string();
    copy.created_at.clear();

    EditDefaultRouteDialog dlg(this, copy, true, visibleMaterials_, allDefaults_, true);
    if (dlg.ShowModal() != wxID_OK) return;

    if (!repo_.insert(copy)) {
        wxMessageBox("Не удалось создать копию:\n" +
                     describeRouteError(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::DefaultRouteChanged,
        wxString::Format("Создана копия: ID %d '%s' (оригинал '%s')",
            copy.id, wxString::FromUTF8(copy.name), wxString::FromUTF8(r->name)));

    reloadList();
    // Выделяем копию: обычно её и правят следом
    selectById(copy.id, true);
}

void DefaultRouteDialog::onHide(wxCommandEvent&) {
    DefaultRoute* r = selectedRoute();
    if (!canEdit_ || !r) return;

    // Соседняя строка: её выделим после скрытия (следующую, а если скрыли
    // последнюю - предыдущую), чтобы не потерять место в списке.
    const long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    int neighborId = 0;
    if (sel >= 0) {
        if (sel + 1 < static_cast<long>(filtered_.size()))
            neighborId = filtered_[sel + 1].id;
        else if (sel > 0)
            neighborId = filtered_[sel - 1].id;
    }

    if (!repo_.hide(r->id)) {
        wxMessageBox("Не удалось скрыть карту:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::DefaultRouteChanged,
        wxString::Format("Скрыта: ID %d '%s' (материал '%s')",
            r->id, wxString::FromUTF8(r->name),
            wxString::FromUTF8(r->material_name)));

    reloadList();
    selectById(neighborId, true);
}

void DefaultRouteDialog::onRestore(wxCommandEvent&) {
    DefaultRoute* r = selectedRoute();
    if (!canEdit_ || !r) return;

    DefaultRoute copy = *r;
    copy.hidden = false;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось восстановить карту:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::DefaultRouteChanged,
        wxString::Format("Восстановлена: ID %d '%s' (материал '%s')",
            copy.id, wxString::FromUTF8(copy.name),
            wxString::FromUTF8(r->material_name)));

    reloadList();
    // Восстановленная карта снова в списке - остаёмся на ней
    selectById(copy.id, true);
}

void DefaultRouteDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void DefaultRouteDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void DefaultRouteDialog::onItemActivated(wxListEvent&) {
    DefaultRoute* r = selectedRoute();
    if (!r) return;

    if (canEdit_) {
        wxCommandEvent dummy;
        onEdit(dummy);
        return;
    }

    // Просмотр: форма только для чтения
    DefaultRoute copy = *r;
    EditDefaultRouteDialog dlg(this, copy, false, visibleMaterials_, allDefaults_, false);
    dlg.ShowModal();
}

void DefaultRouteDialog::onColumnClick(wxListEvent& event) {
    const int keepId = selectedId();
    const int col = event.GetColumn();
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

void DefaultRouteDialog::onSearchChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilter();
    applySort();
    fillList();
    selectById(keepId, false);
    updateButtons();
}

void DefaultRouteDialog::onFilterChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilter();
    applySort();
    fillList();
    selectById(keepId, false);
    updateButtons();
}
