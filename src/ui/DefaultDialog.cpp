#include "utils/HelpManager.h"
#include "ui/DefaultDialog.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <wx/grid.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: редактирование шаблона
// ============================================================
namespace {

constexpr int kMaxSteps = 5;

class EditDefaultDialog : public wxDialog {
public:
    EditDefaultDialog(wxWindow* parent, Default& d, bool isNew,
                      MaterialRepository& materials,
                      ModeRepository& modes,
                      CoolingRepository& cooling)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый шаблон" : "Редактирование шаблона",
                   wxDefaultPosition, wxSize(950, 800),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , d_(d)
    {
        materials.listVisible(materials_);
        modes.listVisible(modes_);
        cooling.listVisible(cooling_);

        createControls();
        fillFromDefault(d_);
        WindowState::attach(this, "dlg.edit_default",
                            wxSize(950, 800), wxSize(760, 620));

        HelpManager::bindF1(this, "dictionaries/defaults");
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        // --- Верхняя часть ---
        wxFlexGridSizer* top = new wxFlexGridSizer(4, 2, 8, 8);
        top->AddGrowableCol(1, 1);

        top->Add(new wxStaticText(this, wxID_ANY, "Имя шаблона:"), 0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY);
        nameCtrl_->SetName("field_name");
        nameCtrl_->SetToolTip("Уникальное имя шаблона, например «Закалка 40Х в масле»");
        top->Add(nameCtrl_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Материал:"), 0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        materialChoice_->Bind(wxEVT_CHOICE, &EditDefaultDialog::onMaterialChanged, this);
        materialChoice_->SetName("field_material");
        materialChoice_->SetToolTip("Марка стали. ГОСТ и Группа подтягиваются автоматически.");
        top->Add(materialChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Режим:"), 0, wxALIGN_CENTER_VERTICAL);
        modeChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : modes_)
            modeChoice_->Append(wxString::FromUTF8(m.name));
        modeChoice_->SetName("field_mode");
        modeChoice_->SetToolTip("Тип операции: закалка, отпуск, отжиг, нормализация...");
        top->Add(modeChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Среда охлаждения:"), 0, wxALIGN_CENTER_VERTICAL);
        coolingChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& c : cooling_)
            coolingChoice_->Append(wxString::FromUTF8(c.name));
        coolingChoice_->SetName("field_cooling");
        coolingChoice_->SetToolTip("Среда охлаждения после нагрева: вода, масло, воздух...");
        top->Add(coolingChoice_, 1, wxEXPAND);

        v->Add(top, 0, wxEXPAND | wxALL, 12);

        // --- Информация о материале ---
        wxFlexGridSizer* info = new wxFlexGridSizer(2, 2, 4, 8);
        info->AddGrowableCol(1, 1);
        info->Add(new wxStaticText(this, wxID_ANY, "ГОСТ:"), 0, wxALIGN_CENTER_VERTICAL);
        gostText_ = new wxStaticText(this, wxID_ANY, "—");
        gostText_->SetForegroundColour(wxColour(100, 100, 100));
        info->Add(gostText_, 1, wxEXPAND);

        info->Add(new wxStaticText(this, wxID_ANY, "Группа:"), 0, wxALIGN_CENTER_VERTICAL);
        groupText_ = new wxStaticText(this, wxID_ANY, "—");
        groupText_->SetForegroundColour(wxColour(100, 100, 100));
        info->Add(groupText_, 1, wxEXPAND);
        v->Add(info, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Шаги (wxGrid) ---
        wxStaticBoxSizer* box = new wxStaticBoxSizer(wxVERTICAL, this, "Шаги (1–5)");
        
        grid_ = new wxGrid(this, wxID_ANY);
        grid_->CreateGrid(kMaxSteps, 5);
        grid_->SetName("grid_steps");
        grid_->SetToolTip("Шаги режима. Нажмите F1 для справки по выбранной ячейке.");
        
        // Внешний вид сетки
        grid_->EnableDragRowSize(false);
        grid_->SetColLabelSize(45); 
        grid_->SetRowLabelSize(40); 
        
        // Заголовки строк (номера шагов)
        for (int i = 0; i < kMaxSteps; ++i)
            grid_->SetRowLabelValue(i, wxString::Format("%d", i + 1));
            
        // Заголовки колонок (перенос строки \n для "двухэтажности")
        grid_->SetColLabelValue(0, "Температура\n°C");
        grid_->SetColLabelValue(1, "Выход\nМин, мин");
        grid_->SetColLabelValue(2, "Выход\nК, мин/мм");
        grid_->SetColLabelValue(3, "Выдержка\nМин, мин");
        grid_->SetColLabelValue(4, "Выдержка\nК, мин/мм");

        // Ширина колонок
        grid_->SetColSize(0, 110);
        grid_->SetColSize(1, 110);
        grid_->SetColSize(2, 110);
        grid_->SetColSize(3, 110);
        grid_->SetColSize(4, 110);

        // Разрешаем редактирование только ячеек (не заголовков)
        grid_->EnableEditing(true);

        box->Add(grid_, 1, wxEXPAND | wxALL, 6);
        v->Add(box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        // --- Примечание ---
        wxStaticBoxSizer* noteBox = new wxStaticBoxSizer(wxVERTICAL, this, "Примечание (из справочника)");
        notesField_ = new NotesField(this, wxSize(-1, 150));
        noteBox->Add(notesField_, 1, wxEXPAND | wxALL, 6);
        v->Add(noteBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
            // F1 на сетке: определить ячейку и открыть справку с якорем
        grid_->Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& event) {
            if (event.GetKeyCode() != WXK_F1) {
                event.Skip();
                return;
            }
            int col = grid_->GetGridCursorCol();
            wxString anchor;
            switch (col) {
                case 0: anchor = "field_temp"; break;
                case 1: anchor = "field_min_rate"; break;
                case 2: anchor = "field_coeff_rate"; break;
                case 3: anchor = "field_min_hold"; break;
                case 4: anchor = "field_coeff_hold"; break;
            }
            HelpManager::showHelp(this, "edit_default", anchor);
        });
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditDefaultDialog::onOk, this, wxID_OK);
        nameCtrl_->SetFocus();
    }

    void fillFromDefault(const Default& d) {
        nameCtrl_->SetValue(wxString::FromUTF8(d.name));
        notesField_->setNote(wxString::FromUTF8(d.notes));

        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == d.material_id) { materialChoice_->SetSelection(i); break; }
        for (size_t i = 0; i < modes_.size(); ++i)
            if (modes_[i].id == d.mode_id) { modeChoice_->SetSelection(i); break; }
        for (size_t i = 0; i < cooling_.size(); ++i)
            if (cooling_[i].id == d.cooling_id) { coolingChoice_->SetSelection(i); break; }

        wxCommandEvent dummy;
        onMaterialChanged(dummy);

        // Очистка полей
        for (int i = 0; i < kMaxSteps; ++i) {
            grid_->SetCellValue(i, 0, "0");
            grid_->SetCellValue(i, 1, "0");
            grid_->SetCellValue(i, 2, "0.0");
            grid_->SetCellValue(i, 3, "0");
            grid_->SetCellValue(i, 4, "0.0");
        }
        
        // Заполнение из данных
        for (const auto& s : d.steps) {
            if (s.number >= 1 && s.number <= kMaxSteps) {
                int i = s.number - 1;
                grid_->SetCellValue(i, 0, wxString::Format("%d", s.temp));
                grid_->SetCellValue(i, 1, wxString::Format("%d", s.min_rate));
                grid_->SetCellValue(i, 2, wxString::Format("%.1f", s.coeff_rate));
                grid_->SetCellValue(i, 3, wxString::Format("%d", s.min_hold));
                grid_->SetCellValue(i, 4, wxString::Format("%.1f", s.coeff_hold));
            }
        }
    }

    void onMaterialChanged(wxCommandEvent&) {
        int sel = materialChoice_->GetSelection();
        if (sel != wxNOT_FOUND && sel < static_cast<int>(materials_.size())) {
            const auto& m = materials_[sel];
            gostText_->SetLabel(m.gost.empty() ? "—" : wxString::FromUTF8(m.gost));
            groupText_->SetLabel(m.group_name.empty() ? "—" : wxString::FromUTF8(m.group_name));
        } else {
            gostText_->SetLabel("—");
            groupText_->SetLabel("—");
        }
    }

    bool collectToDefault() {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Имя шаблона не может быть пустым.", "Ошибка", wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return false;
        }
        if (materialChoice_->GetSelection() == wxNOT_FOUND ||
            modeChoice_->GetSelection() == wxNOT_FOUND ||
            coolingChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите материал, режим и среду охлаждения.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }

        d_.name = name.utf8_string();

        int mi = materialChoice_->GetSelection();
        d_.material_id   = materials_[mi].id;
        d_.material_name = materials_[mi].name;
        d_.material_gost = materials_[mi].gost;
        d_.material_group = materials_[mi].group_name;

        int moi = modeChoice_->GetSelection();
        d_.mode_id   = modes_[moi].id;
        d_.mode_name = modes_[moi].name;

        int ci = coolingChoice_->GetSelection();
        d_.cooling_id   = cooling_[ci].id;
        d_.cooling_name = cooling_[ci].name;

        d_.notes = notesField_->note().utf8_string();

        d_.steps.clear();
        int next_number = 1;
        for (int i = 0; i < kMaxSteps; ++i) {
            int temp = 0;
            if (!grid_->GetCellValue(i, 0).ToInt(&temp) || temp <= 0) continue;
            
            DefaultStep s;
            s.number     = next_number++;
            s.temp       = temp;
            
            long minR = 0;
            grid_->GetCellValue(i, 1).ToLong(&minR);
            s.min_rate = static_cast<int>(minR);
            
            double coeffR = 0;
            grid_->GetCellValue(i, 2).ToDouble(&coeffR);
            s.coeff_rate = coeffR;
            
            long minH = 0;
            grid_->GetCellValue(i, 3).ToLong(&minH);
            s.min_hold = static_cast<int>(minH);
            
            double coeffH = 0;
            grid_->GetCellValue(i, 4).ToDouble(&coeffH);
            s.coeff_hold = coeffH;
            
            d_.steps.push_back(s);
        }
        if (d_.steps.empty()) {
            wxMessageBox("Нужен хотя бы один шаг: укажите температуру > 0.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        return true;
    }

    void onOk(wxCommandEvent&) {
        if (!collectToDefault()) return;
        EndModal(wxID_OK);
    }

    Default&             d_;
    std::vector<Material> materials_;
    std::vector<Mode>     modes_;
    std::vector<Cooling>  cooling_;

    wxTextCtrl*       nameCtrl_;
    wxChoice*         materialChoice_;
    wxChoice*         modeChoice_;
    wxChoice*         coolingChoice_;
    NotesField*       notesField_ = nullptr;
    wxStaticText*     gostText_;
    wxStaticText*     groupText_;
    
    wxGrid*           grid_;
};

} // namespace

// ============================================================
//  DefaultDialog
// ============================================================
DefaultDialog::DefaultDialog(wxWindow* parent,
                             DefaultRepository&  repo,
                             MaterialRepository& materials,
                             ModeRepository&     modes,
                             CoolingRepository&  cooling,
                             bool canEdit)
    : wxDialog(parent, wxID_ANY, "Шаблоны рецептов",
               wxDefaultPosition, wxSize(1000, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materials_(materials)
    , modes_(modes)
    , cooling_(cooling)
    , canEdit_(canEdit)
{
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.defaults",
                        wxSize(1000, 600), wxSize(700, 420));
    HelpManager::bindF1(this, "dictionaries/defaults");
}

void DefaultDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Поиск и фильтры ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Поиск:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    searchCtrl_ = new wxTextCtrl(this, wxID_ANY);
    searchCtrl_->SetToolTip("Поиск по подстроке: имя шаблона и примечание. Регистр не важен.");
    filterRow->Add(searchCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    materialFilter_ = new wxChoice(this, wxID_ANY);
    materialFilter_->Append("Все");
    materials_.listVisible(filterMaterials_);
    for (const auto& m : filterMaterials_)
        materialFilter_->Append(wxString::FromUTF8(m.name));
    materialFilter_->SetSelection(0);
    filterRow->Add(materialFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    modeFilter_ = new wxChoice(this, wxID_ANY);
    modeFilter_->Append("Все");
    modes_.listVisible(filterModes_);
    for (const auto& m : filterModes_)
        modeFilter_->Append(wxString::FromUTF8(m.name));
    modeFilter_->SetSelection(0);
    filterRow->Add(modeFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Среда:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    coolingFilter_ = new wxChoice(this, wxID_ANY);
    coolingFilter_->Append("Все");
    cooling_.listVisible(filterCoolings_);
    for (const auto& c : filterCoolings_)
        coolingFilter_->Append(wxString::FromUTF8(c.name));
    coolingFilter_->SetSelection(0);
    filterRow->Add(coolingFilter_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(filterRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip("Список шаблонов рецептов. Двойной клик — редактирование. "
                      "Клик по заголовку — сортировка.");
    list_->AppendColumn("Имя шаблона", wxLIST_FORMAT_LEFT, 300);
    list_->AppendColumn("Материал",    wxLIST_FORMAT_LEFT, 150);
    list_->AppendColumn("Режим",       wxLIST_FORMAT_LEFT, 150);
    list_->AppendColumn("Среда",       wxLIST_FORMAT_LEFT, 130);
    list_->AppendColumn("Скрыт",       wxLIST_FORMAT_CENTER, 60);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_     = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_    = new wxButton(this, wxID_ANY, "Изменить");
    btnHide_    = new wxButton(this, wxID_ANY, "Скрыть");
    btnRestore_ = new wxButton(this, wxID_ANY, "Восстановить");
    btnClose_   = new wxButton(this, wxID_CANCEL, "Закрыть");

    h->Add(btnAdd_,     0, wxRIGHT, 6);
    h->Add(btnEdit_,    0, wxRIGHT, 6);
    h->Add(btnHide_,    0, wxRIGHT, 6);
    h->Add(btnRestore_, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,   0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &DefaultDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &DefaultDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &DefaultDialog::onHide,    this, btnHide_->GetId());
    Bind(wxEVT_BUTTON, &DefaultDialog::onRestore, this, btnRestore_->GetId());
    Bind(wxEVT_BUTTON, &DefaultDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &DefaultDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &DefaultDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &DefaultDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &DefaultDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_TEXT,                 &DefaultDialog::onSearchChanged,    this, searchCtrl_->GetId());
    Bind(wxEVT_CHOICE,               &DefaultDialog::onFilterChanged,    this, materialFilter_->GetId());
    Bind(wxEVT_CHOICE,               &DefaultDialog::onFilterChanged,    this, modeFilter_->GetId());
    Bind(wxEVT_CHOICE,               &DefaultDialog::onFilterChanged,    this, coolingFilter_->GetId());

    updateButtons();

    // Оператору справочник доступен только для просмотра
    if (!canEdit_) {
        const wxString tip = "Только администратор может менять справочники.";
        btnAdd_->SetToolTip(tip);
        btnEdit_->SetToolTip(tip);
        btnHide_->SetToolTip(tip);
        btnRestore_->SetToolTip(tip);
        list_->SetToolTip("Шаблоны доступны только для просмотра.");
    }
}

void DefaultDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить шаблоны:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applyFilter();
    applySort();
    fillList();
    updateButtons();
}

void DefaultDialog::applyFilter() {
    filtered_.clear();
    const wxString pattern = searchCtrl_->GetValue().Trim().Trim(false).Lower();

    int matId = 0, modeId = 0, coolId = 0;
    const int msel = materialFilter_->GetSelection();
    if (msel > 0 && msel <= static_cast<int>(filterMaterials_.size()))
        matId = filterMaterials_[msel - 1].id;
    const int msel2 = modeFilter_->GetSelection();
    if (msel2 > 0 && msel2 <= static_cast<int>(filterModes_.size()))
        modeId = filterModes_[msel2 - 1].id;
    const int csel = coolingFilter_->GetSelection();
    if (csel > 0 && csel <= static_cast<int>(filterCoolings_.size()))
        coolId = filterCoolings_[csel - 1].id;

    for (const auto& d : items_) {
        if (matId  && d.material_id != matId)  continue;
        if (modeId && d.mode_id     != modeId) continue;
        if (coolId && d.cooling_id  != coolId) continue;
        if (!pattern.IsEmpty()) {
            const wxString hay = wxString::FromUTF8(d.name) + "\n" +
                                 wxString::FromUTF8(d.notes);
            if (hay.Lower().Find(pattern) == wxNOT_FOUND) continue;
        }
        filtered_.push_back(d);
    }
}

void DefaultDialog::applySort() {
    std::sort(filtered_.begin(), filtered_.end(), [this](const Default& a, const Default& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.name.compare(b.name); break;
        case 1: cmp = a.material_name.compare(b.material_name); break;
        case 2: cmp = a.mode_name.compare(b.mode_name); break;
        case 3: cmp = a.cooling_name.compare(b.cooling_name); break;
        case 4: cmp = (a.hidden < b.hidden) ? -1 : (a.hidden > b.hidden ? 1 : 0); break;
        default: cmp = 0; break;
        }
        if (cmp == 0) cmp = a.name.compare(b.name);
        if (cmp == 0) cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0);
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void DefaultDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "Имя шаблона", "Материал", "Режим", "Среда", "Скрыт" };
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

    long i = 0;
    for (const auto& d : filtered_) {
        long row = list_->InsertItem(i, wxString::FromUTF8(d.name));
        list_->SetItem(row, 1, wxString::FromUTF8(d.material_name));
        list_->SetItem(row, 2, wxString::FromUTF8(d.mode_name));
        list_->SetItem(row, 3, wxString::FromUTF8(d.cooling_name));
        list_->SetItem(row, 4, d.hidden ? "да" : "");
        if (d.hidden) list_->SetItemTextColour(row, wxColour(150, 150, 150));
        ++i;
    }
}

void DefaultDialog::updateButtons() {
    Default* d = selectedDefault();
    btnAdd_->Enable(canEdit_);
    btnEdit_->Enable(canEdit_ && d != nullptr);
    btnHide_->Enable(canEdit_ && d != nullptr && !d->hidden);
    btnRestore_->Enable(canEdit_ && d != nullptr && d->hidden);
}

Default* DefaultDialog::selectedDefault() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

int DefaultDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return 0;
    return filtered_[sel].id;
}

// Выделить шаблон по id после перезагрузки списка и прокрутить к нему.
// Строки в list_ идут в том же порядке, что и filtered_.
void DefaultDialog::selectById(int id, bool focus) {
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

void DefaultDialog::onAdd(wxCommandEvent&) {
    if (!canEdit_) return;
    Default d;
    EditDefaultDialog dlg(this, d, true, materials_, modes_, cooling_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(d)) {
        wxMessageBox("Не удалось добавить шаблон:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::DefaultCreated,
        wxString::Format("ID %d '%s', шагов: %d",
            d.id, wxString::FromUTF8(d.name.c_str()), static_cast<int>(d.steps.size())));
    reloadList();
    // Выделяем только что созданный шаблон
    selectById(d.id, true);
}

void DefaultDialog::onEdit(wxCommandEvent&) {
    Default* d = selectedDefault();
    if (!canEdit_ || !d) return;
    const int keepId = d->id;   // id при правке не меняется: по нему и вернёмся
    Default copy = *d;
    EditDefaultDialog dlg(this, copy, false, materials_, modes_, cooling_);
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
    wxString ch;
    EventLog::diff("Имя",      d->name,          copy.name,          ch);
    EventLog::diff("Материал", d->material_name, copy.material_name, ch);
    EventLog::diff("Режим",    d->mode_name,     copy.mode_name,     ch);
    EventLog::diff("Среда",    d->cooling_name,  copy.cooling_name,  ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::DefaultUpdated,
            wxString::Format("ID %d '%s': %s", d->id, wxString::FromUTF8(d->name.c_str()), ch));
    reloadList();
    // Возвращаемся на ту же строку: шаблон мог переименоваться, id тот же
    selectById(keepId, true);
}

void DefaultDialog::onHide(wxCommandEvent&) {
    Default* d = selectedDefault();
    if (!canEdit_ || !d) return;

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

    if (!repo_.hide(d->id)) {
        wxMessageBox("Не удалось скрыть запись:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::DefaultHidden,
        wxString::Format("ID %d '%s'", d->id, wxString::FromUTF8(d->name.c_str())));
    reloadList();
    selectById(neighborId, true);
}

void DefaultDialog::onRestore(wxCommandEvent&) {
    Default* d = selectedDefault();
    if (!canEdit_ || !d) return;
    Default copy = *d;
    copy.hidden = false;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось восстановить запись:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::DefaultRestored,
        wxString::Format("ID %d '%s'", copy.id, wxString::FromUTF8(copy.name.c_str())));
    reloadList();
    // Восстановленный шаблон снова в списке - остаёмся на нём
    selectById(copy.id, true);
}

void DefaultDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void DefaultDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void DefaultDialog::onItemActivated(wxListEvent&) {
    if (!canEdit_) return;
    wxCommandEvent dummy;
    onEdit(dummy);
}

void DefaultDialog::onColumnClick(wxListEvent& event) {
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

void DefaultDialog::onSearchChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilter();
    applySort();
    fillList();
    selectById(keepId, false);
    updateButtons();
}

void DefaultDialog::onFilterChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilter();
    applySort();
    fillList();
    selectById(keepId, false);
    updateButtons();
}
