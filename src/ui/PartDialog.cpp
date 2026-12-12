#include "ui/PartDialog.h"
#include "ui/SelectDefaultDialog.h"
#include "services/EventLog.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <algorithm>
#include <cmath>

// ============================================================
//  Вспомогательный диалог: редактирование одного рецепта
// ============================================================
namespace {

constexpr int kMaxSteps = 5;

int calcStepTime(int minVal, double coeff, double thickness) {
    if (thickness <= 0.0) return minVal;
    if (coeff <= 0.0)     return minVal;
    int calc = static_cast<int>(std::round(coeff * thickness));
    return std::max(minVal, calc);
}

class EditPartDialog : public wxDialog {
public:
    EditPartDialog(wxWindow* parent, Part& p, bool isNew,
                   MaterialRepository& materials,
                   ModeRepository& modes,
                   CoolingRepository& cooling,
                   DefaultRepository& defaults,
                   bool selectNameFirst = false)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый рецепт" : "Редактирование рецепта",
                   wxDefaultPosition, wxSize(760, 660),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , p_(p)
        , defaults_(defaults)
    {
        materials.listVisible(materials_);
        modes.listVisible(modes_);
        cooling.listVisible(cooling_);

        createControls();
        fillFromPart(p_);
        CentreOnParent();

        if (selectNameFirst) {
            nameCtrl_->SelectAll();
        }
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* top = new wxFlexGridSizer(6, 2, 8, 8);
        top->AddGrowableCol(1, 1);

        top->Add(new wxStaticText(this, wxID_ANY, "Название:"),
                 0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY);
        nameCtrl_->SetToolTip("Уникальное имя рецепта. Например: Матрица Ф30 40Х или Ст45 v2.");
        top->Add(nameCtrl_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                 0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        materialChoice_->SetToolTip("Марка стали. Рецепт привязан к конкретному материалу.");
        top->Add(materialChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
                 0, wxALIGN_CENTER_VERTICAL);
        modeChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : modes_)
            modeChoice_->Append(wxString::FromUTF8(m.name));
        modeChoice_->SetToolTip("Тип операции: закалка, отпуск, отжиг, нормализация.");
        top->Add(modeChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Среда охлаждения:"),
                 0, wxALIGN_CENTER_VERTICAL);
        coolingChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& c : cooling_)
            coolingChoice_->Append(wxString::FromUTF8(c.name));
        coolingChoice_->SetToolTip("Что использовать для охлаждения после нагрева: вода, масло, воздух, с печью.");
        top->Add(coolingChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Толщина, мм:"),
                 0, wxALIGN_CENTER_VERTICAL);
        thicknessCtrl_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
                                              wxDefaultPosition, wxDefaultSize,
                                              wxSP_ARROW_KEYS, 0.0, 500.0, 0.0, 0.1);
        thicknessCtrl_->SetDigits(1);
        thicknessCtrl_->SetToolTip(
            "Толщина детали в мм. Используется для расчёта времени при загрузке "
            "шагов из справочника: время = max(минимум, коэффициент * толщина). "
            "0 = не указана (будут взяты минимальные времена).");
        top->Add(thicknessCtrl_, 0);

        top->Add(new wxStaticText(this, wxID_ANY, "Примечание:"),
                 0, wxALIGN_TOP);
        notesCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                    wxDefaultPosition, wxSize(-1, 60),
                                    wxTE_MULTILINE);
        notesCtrl_->SetToolTip("Свободный текст: особенности детали, результаты прошлых запусков.");
        top->Add(notesCtrl_, 1, wxEXPAND);

        v->Add(top, 0, wxEXPAND | wxALL, 12);

        wxStaticBoxSizer* box = new wxStaticBoxSizer(wxVERTICAL, this, "Шаги (1-5)");
        wxFlexGridSizer* grid = new wxFlexGridSizer(kMaxSteps + 1, 4, 6, 6);
        grid->AddGrowableCol(1, 1);
        grid->AddGrowableCol(2, 1);
        grid->AddGrowableCol(3, 1);

        grid->Add(new wxStaticText(this, wxID_ANY, "№"), 0, wxALIGN_CENTER);
        grid->Add(new wxStaticText(this, wxID_ANY, "Температура, °C"), 0, wxALIGN_CENTER);
        grid->Add(new wxStaticText(this, wxID_ANY, "Выход, мин"), 0, wxALIGN_CENTER);
        grid->Add(new wxStaticText(this, wxID_ANY, "Выдержка, мин"), 0, wxALIGN_CENTER);

        for (int i = 0; i < kMaxSteps; ++i) {
            grid->Add(new wxStaticText(this, wxID_ANY,
                          wxString::Format("%d", i + 1)),
                      0, wxALIGN_CENTER_VERTICAL);
            tempCtrl_[i] = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                          wxDefaultPosition, wxDefaultSize,
                                          wxSP_ARROW_KEYS, 0, 1260, 0);
            tempCtrl_[i]->SetToolTip("Целевая температура шага, °C. 0 = шаг не используется.");

            rateCtrl_[i] = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                          wxDefaultPosition, wxDefaultSize,
                                          wxSP_ARROW_KEYS, 0, 1092, 0);
            rateCtrl_[i]->SetToolTip("Время выхода на температуру, мин. Рассчитывается по толщине при загрузке из справочника.");

            holdCtrl_[i] = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                          wxDefaultPosition, wxDefaultSize,
                                          wxSP_ARROW_KEYS, 0, 1092, 0);
            holdCtrl_[i]->SetToolTip("Время выдержки при температуре, мин. Рассчитывается по толщине при загрузке из справочника.");

            grid->Add(tempCtrl_[i], 1, wxEXPAND);
            grid->Add(rateCtrl_[i], 1, wxEXPAND);
            grid->Add(holdCtrl_[i], 1, wxEXPAND);
        }

        box->Add(grid, 1, wxEXPAND | wxALL, 6);

        wxBoxSizer* loadRow = new wxBoxSizer(wxHORIZONTAL);
        btnLoadFromDefaults_ = new wxButton(this, wxID_ANY,
            "Загрузить из справочника (материал + режим)");
        btnLoadFromDefaults_->SetToolTip(
            "Открывает список шаблонов для выбранных материала и режима. "
            "Времена шагов рассчитываются по толщине детали.");
        loadRow->Add(btnLoadFromDefaults_, 0);
        loadRow->AddStretchSpacer();
        box->Add(loadRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        v->Add(box, 1, wxEXPAND | wxLEFT | wxRIGHT, 12);

        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
               wxEXPAND | wxALL, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditPartDialog::onOk,               this, wxID_OK);
        Bind(wxEVT_BUTTON, &EditPartDialog::onLoadFromDefaults, this,
             btnLoadFromDefaults_->GetId());
        nameCtrl_->SetFocus();
    }

    void fillFromPart(const Part& p) {
        nameCtrl_->SetValue(wxString::FromUTF8(p.name));
        notesCtrl_->SetValue(wxString::FromUTF8(p.notes));
        thicknessCtrl_->SetValue(p.thickness);

        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == p.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < modes_.size(); ++i)
            if (modes_[i].id == p.mode_id) {
                modeChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < cooling_.size(); ++i)
            if (cooling_[i].id == p.cooling_id) {
                coolingChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        for (int i = 0; i < kMaxSteps; ++i) {
            tempCtrl_[i]->SetValue(0);
            rateCtrl_[i]->SetValue(0);
            holdCtrl_[i]->SetValue(0);
        }
        for (const auto& s : p.steps) {
            if (s.number >= 1 && s.number <= kMaxSteps) {
                int i = s.number - 1;
                tempCtrl_[i]->SetValue(s.temp);
                rateCtrl_[i]->SetValue(s.rate_min);
                holdCtrl_[i]->SetValue(s.hold_min);
            }
        }
    }

    void onLoadFromDefaults(wxCommandEvent&) {
        int currentMatId = 0, currentModeId = 0;
        int matSel = materialChoice_->GetSelection();
        if (matSel != wxNOT_FOUND && matSel < static_cast<int>(materials_.size()))
            currentMatId = materials_[matSel].id;
        int modeSel = modeChoice_->GetSelection();
        if (modeSel != wxNOT_FOUND && modeSel < static_cast<int>(modes_.size()))
            currentModeId = modes_[modeSel].id;

        SelectDefaultDialog dlg(this, defaults_, materials_, modes_,
                                currentMatId, currentModeId);
        if (dlg.ShowModal() != wxID_OK) return;

        const Default& d = dlg.selectedDefault();

        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == d.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < modes_.size(); ++i)
            if (modes_[i].id == d.mode_id) {
                modeChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < cooling_.size(); ++i)
            if (cooling_[i].id == d.cooling_id) {
                coolingChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        double thickness = thicknessCtrl_->GetValue();

        for (int i = 0; i < kMaxSteps; ++i) {
            tempCtrl_[i]->SetValue(0);
            rateCtrl_[i]->SetValue(0);
            holdCtrl_[i]->SetValue(0);
        }

        int idx = 0;
        for (const auto& s : d.steps) {
            if (idx >= kMaxSteps) break;
            int rate = calcStepTime(s.min_rate, s.coeff_rate, thickness);
            int hold = calcStepTime(s.min_hold, s.coeff_hold, thickness);
            tempCtrl_[idx]->SetValue(s.temp);
            rateCtrl_[idx]->SetValue(rate);
            holdCtrl_[idx]->SetValue(hold);
            ++idx;
        }

        wxString msg = wxString::Format(
            "Загружено шагов: %d из шаблона \"%s\".\n",
            static_cast<int>(d.steps.size()),
            wxString::FromUTF8(d.name));

        if (thickness <= 0.0) {
            msg += "\nТолщина не указана - использованы минимальные времена.";
        } else {
            msg += wxString::Format("\nРасчёт по толщине %.1f мм.", thickness);
        }

        wxMessageBox(msg, "Загрузка из справочника", wxOK | wxICON_INFORMATION, this);
    }

    bool collectToPart() {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название не может быть пустым.", "Ошибка", wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return false;
        }
        if (materialChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите материал.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        if (modeChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите режим.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        if (coolingChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите среду охлаждения.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }

        p_.name = name.utf8_string();

        int mi = materialChoice_->GetSelection();
        p_.material_id   = materials_[mi].id;
        p_.material_name = materials_[mi].name;

        int moi = modeChoice_->GetSelection();
        p_.mode_id   = modes_[moi].id;
        p_.mode_name = modes_[moi].name;

        int ci = coolingChoice_->GetSelection();
        p_.cooling_id   = cooling_[ci].id;
        p_.cooling_name = cooling_[ci].name;

        p_.thickness = thicknessCtrl_->GetValue();
        p_.notes     = notesCtrl_->GetValue().utf8_string();

        p_.steps.clear();
        int next_number = 1;
        for (int i = 0; i < kMaxSteps; ++i) {
            int temp = tempCtrl_[i]->GetValue();
            if (temp <= 0) continue;
            Step s;
            s.number   = next_number++;
            s.temp     = temp;
            s.rate_min = rateCtrl_[i]->GetValue();
            s.hold_min = holdCtrl_[i]->GetValue();
            p_.steps.push_back(s);
        }
        if (p_.steps.empty()) {
            wxMessageBox("Нужен хотя бы один шаг: укажите температуру > 0.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        return true;
    }

    void onOk(wxCommandEvent&) {
        if (!collectToPart()) return;
        EndModal(wxID_OK);
    }

    Part&                p_;
    DefaultRepository&   defaults_;
    std::vector<Material> materials_;
    std::vector<Mode>     modes_;
    std::vector<Cooling>  cooling_;

    wxTextCtrl*       nameCtrl_;
    wxChoice*         materialChoice_;
    wxChoice*         modeChoice_;
    wxChoice*         coolingChoice_;
    wxSpinCtrlDouble* thicknessCtrl_;
    wxTextCtrl*       notesCtrl_;

    wxSpinCtrl* tempCtrl_[kMaxSteps];
    wxSpinCtrl* rateCtrl_[kMaxSteps];
    wxSpinCtrl* holdCtrl_[kMaxSteps];

    wxButton* btnLoadFromDefaults_;
};

} // namespace

// ============================================================
//  PartDialog
// ============================================================
PartDialog::PartDialog(wxWindow* parent,
                       PartRepository&     repo,
                       MaterialRepository& materials,
                       ModeRepository&     modes,
                       CoolingRepository&  cooling,
                       DefaultRepository&  defaults,
                       bool allowLoad,
                       int  presetSlot,
                       int  presetMaterialId,
                       int  presetModeId)
    : wxDialog(parent, wxID_ANY,
               allowLoad ? "Загрузка рецепта в печь" : "Выбор рецепта",
               wxDefaultPosition, wxSize(1000, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materials_(materials)
    , modes_(modes)
    , cooling_(cooling)
    , defaults_(defaults)
    , allowLoad_(allowLoad)
    , presetSlot_(presetSlot)
    , presetMaterialId_(presetMaterialId)
    , presetModeId_(presetModeId)
{
    materials.listVisible(visibleMaterials_);
    modes.listVisible(visibleModes_);

    createControls();

    // Предустановка фильтров
    for (size_t i = 0; i < visibleMaterials_.size(); ++i) {
        if (visibleMaterials_[i].id == presetMaterialId_) {
            materialFilter_->SetSelection(static_cast<int>(i) + 1);
            break;
        }
    }
    for (size_t i = 0; i < visibleModes_.size(); ++i) {
        if (visibleModes_[i].id == presetModeId_) {
            modeFilter_->SetSelection(static_cast<int>(i) + 1);
            break;
        }
    }

    reloadList();
    CentreOnParent();
}

void PartDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Фильтры ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);
    filterRow->Add(new wxStaticText(this, wxID_ANY, "Имя:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    nameFilter_ = new wxTextCtrl(this, wxID_ANY);
    filterRow->Add(nameFilter_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    materialFilter_ = new wxChoice(this, wxID_ANY);
    materialFilter_->Append("Все");
    for (const auto& m : visibleMaterials_)
        materialFilter_->Append(wxString::FromUTF8(m.name));
    materialFilter_->SetSelection(0);
    filterRow->Add(materialFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    modeFilter_ = new wxChoice(this, wxID_ANY);
    modeFilter_->Append("Все");
    for (const auto& m : visibleModes_)
        modeFilter_->Append(wxString::FromUTF8(m.name));
    modeFilter_->SetSelection(0);
    filterRow->Add(modeFilter_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(filterRow, 0, wxEXPAND | wxALL, 8);

    // --- Таблица ---
    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Название",   wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Материал",   wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Режим",      wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Среда",      wxLIST_FORMAT_LEFT, 100);
    list_->AppendColumn("Толщ.",      wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Шагов",      wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 280);

    v->Add(list_, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    // --- Нижняя часть: слот + кнопки ---
    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);

    if (allowLoad_ && presetSlot_ == 0) {
        h->Add(new wxStaticText(this, wxID_ANY, "Программа ТРМ251:"),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

        slotChoice_ = new wxChoice(this, wxID_ANY);
        slotChoice_->Append("1");
        slotChoice_->Append("2");
        slotChoice_->Append("3");
        slotChoice_->SetSelection(0);
        h->Add(slotChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);
    } else {
        slotChoice_ = nullptr;
        selectedSlot_ = presetSlot_ > 0 ? presetSlot_ : 1;
    }

    btnAdd_    = new wxButton(this, wxID_ANY, "Добавить");
    btnCopy_   = new wxButton(this, wxID_ANY, "Копировать");
    btnEdit_   = new wxButton(this, wxID_ANY, "Изменить");
    btnRemove_ = new wxButton(this, wxID_ANY, "Удалить");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnCopy_,   0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 20);

    h->AddStretchSpacer();

    if (allowLoad_) {
        btnLoad_ = new wxButton(this, wxID_OK, "Загрузить в печь");
        h->Add(btnLoad_, 0, wxRIGHT, 6);
    } else {
        btnLoad_ = new wxButton(this, wxID_OK, "Выбрать");
        h->Add(btnLoad_, 0, wxRIGHT, 6);
    }

    btnClose_ = new wxButton(this, wxID_CANCEL, "Отмена");
    h->Add(btnClose_, 0);

    v->Add(h, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &PartDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onCopy,    this, btnCopy_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onLoadClicked, this, wxID_OK);
    Bind(wxEVT_BUTTON, &PartDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_TEXT,   &PartDialog::onFilterText,    this, nameFilter_->GetId());
    Bind(wxEVT_CHOICE, &PartDialog::onFilterChanged, this, materialFilter_->GetId());
    Bind(wxEVT_CHOICE, &PartDialog::onFilterChanged, this, modeFilter_->GetId());
    Bind(wxEVT_LIST_ITEM_SELECTED,   &PartDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &PartDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &PartDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &PartDialog::onColumnClick,      this, list_->GetId());

    updateButtons();
}

void PartDialog::reloadList() {
    if (!repo_.listAll(allParts_)) {
        wxMessageBox("Не удалось загрузить рецепты:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        allParts_.clear();
    }
    applyFilters();
    applySort();
    fillList();
    updateButtons();
}

void PartDialog::applyFilters() {
    filtered_.clear();

    wxString namePattern = nameFilter_->GetValue().Trim().Trim(false).Lower();
    int matSel = materialFilter_->GetSelection();
    int modSel = modeFilter_->GetSelection();
    int matId = (matSel > 0 && matSel <= static_cast<int>(visibleMaterials_.size()))
                ? visibleMaterials_[matSel - 1].id : 0;
    int modId = (modSel > 0 && modSel <= static_cast<int>(visibleModes_.size()))
                ? visibleModes_[modSel - 1].id : 0;

    for (const auto& p : allParts_) {
        if (matId > 0 && p.material_id != matId) continue;
        if (modId > 0 && p.mode_id != modId) continue;
        if (!namePattern.IsEmpty()) {
            wxString pn = wxString::FromUTF8(p.name).Lower();
            if (pn.Find(namePattern) == wxNOT_FOUND) continue;
        }
        filtered_.push_back(p);
    }
}

void PartDialog::applySort() {
    std::sort(filtered_.begin(), filtered_.end(), [this](const Part& a, const Part& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.name.compare(b.name); break;
        case 1: cmp = a.material_name.compare(b.material_name); break;
        case 2: cmp = a.mode_name.compare(b.mode_name); break;
        case 3: cmp = a.cooling_name.compare(b.cooling_name); break;
        case 4: cmp = (a.thickness < b.thickness) ? -1 : (a.thickness > b.thickness ? 1 : 0); break;
        case 5: cmp = (a.steps.size() < b.steps.size()) ? -1 : (a.steps.size() > b.steps.size() ? 1 : 0); break;
        case 6: cmp = a.notes.compare(b.notes); break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void PartDialog::fillList() {
    list_->DeleteAllItems();

    long row = 0;
    for (const auto& p : filtered_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(p.name));
        list_->SetItem(id, 1, wxString::FromUTF8(p.material_name));
        list_->SetItem(id, 2, wxString::FromUTF8(p.mode_name));
        list_->SetItem(id, 3, wxString::FromUTF8(p.cooling_name));
        list_->SetItem(id, 4, p.thickness > 0.0
                              ? wxString::Format("%.1f", p.thickness) : wxString("-"));
        list_->SetItem(id, 5, wxString::Format("%d", static_cast<int>(p.steps.size())));
        wxString notes = wxString::FromUTF8(p.notes);
        list_->SetItem(id, 6, notes.length() > 50 ? notes.Left(50) + "..." : notes);
        ++row;
    }
}

void PartDialog::updateButtons() {
    Part* p = selectedPartPtr();
    btnEdit_->Enable(p != nullptr);
    btnRemove_->Enable(p != nullptr);
    btnCopy_->Enable(p != nullptr);
    btnLoad_->Enable(p != nullptr);
}

Part* PartDialog::selectedPartPtr() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

void PartDialog::onFilterText(wxCommandEvent&) {
    applyFilters();
    applySort();
    fillList();
    updateButtons();
}

void PartDialog::onFilterChanged(wxCommandEvent&) {
    applyFilters();
    applySort();
    fillList();
    updateButtons();
}

void PartDialog::onColumnClick(wxListEvent& event) {
    int col = event.GetColumn();
    if (col == sortColumn_) sortAsc_ = !sortAsc_;
    else { sortColumn_ = col; sortAsc_ = true; }
    applySort();
    fillList();
    updateButtons();
}

void PartDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void PartDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    if (allowLoad_) onLoadClicked(dummy);
    else onEdit(dummy);
}

void PartDialog::onLoadClicked(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) {
        wxMessageBox("Выберите рецепт.", "Выбор рецепта", wxOK | wxICON_WARNING, this);
        return;
    }
    if (p->steps.empty()) {
        wxMessageBox("У выбранного рецепта нет шагов.", "Выбор рецепта", wxOK | wxICON_WARNING, this);
        return;
    }
    selectedPart_ = *p;
    if (slotChoice_) selectedSlot_ = slotChoice_->GetSelection() + 1;
    EndModal(wxID_OK);
}

void PartDialog::onNotesDblClick(wxListEvent&) {
    // (не используется, двойной клик = выбрать/изменить)
}

void PartDialog::onAdd(wxCommandEvent&) {
    Part p;
    EditPartDialog dlg(this, p, true, materials_, modes_, cooling_, defaults_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(p)) {
        wxMessageBox("Не удалось добавить рецепт:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartCreated,
        wxString::Format("ID %d '%s', шаги: %s",
            p.id, wxString::FromUTF8(p.name.c_str()),
            EventLog::stepsToString(p.steps)));
    reloadList();
}

void PartDialog::onCopy(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) return;
    Part copy = *p;
    copy.id = 0;
    copy.name += "_копия";
    copy.created_at.clear();
    copy.updated_at.clear();

    EditPartDialog dlg(this, copy, true, materials_, modes_, cooling_, defaults_, true);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(copy)) {
        wxMessageBox("Не удалось создать копию:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartCopied,
        wxString::Format("ID %d '%s', оригинал ID %d '%s'",
            copy.id, wxString::FromUTF8(copy.name.c_str()),
            p->id, wxString::FromUTF8(p->name.c_str())));
    reloadList();
}

void PartDialog::onEdit(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) return;
    Part copy = *p;
    EditPartDialog dlg(this, copy, false, materials_, modes_, cooling_, defaults_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    wxString ch;
    EventLog::diff("Название",  p->name,          copy.name,          ch);
    EventLog::diff("Материал",  p->material_name, copy.material_name, ch);
    EventLog::diff("Режим",     p->mode_name,     copy.mode_name,     ch);
    EventLog::diff("Среда",     p->cooling_name,  copy.cooling_name,  ch);
    EventLog::diff("Толщина",   p->thickness,     copy.thickness,     ch);
    EventLog::diffSteps(p->steps, copy.steps, ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::PartUpdated,
            wxString::Format("ID %d '%s': %s", p->id, wxString::FromUTF8(p->name.c_str()), ch));
    reloadList();
}

void PartDialog::onRemove(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) return;
    int answer = wxMessageBox(
        wxString::Format("Удалить рецепт \"%s\"?", wxString::FromUTF8(p->name)),
        "Удаление рецепта", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (answer != wxYES) return;
    if (!repo_.remove(p->id)) {
        wxMessageBox("Не удалось удалить:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartDeleted,
        wxString::Format("ID %d '%s'", p->id, wxString::FromUTF8(p->name.c_str())));
    reloadList();
}

void PartDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}