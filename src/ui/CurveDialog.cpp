#include "ui/CurveDialog.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: одна точка отпуска.
//  canEdit = false — просмотр: поля только для чтения, кнопка «Закрыть».
// ============================================================
namespace {

class EditCurvePointDialog : public wxDialog {
public:
    EditCurvePointDialog(wxWindow* parent, CurvePoint& p, bool isNew,
                         const std::vector<Material>& materials,
                         const std::vector<Mode>& modes,
                         bool canEdit)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новая точка отпуска"
                         : (canEdit ? "Точка отпуска"
                                    : "Точка отпуска (просмотр)"),
                   wxDefaultPosition, wxSize(620, 620),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , p_(p)
        , materials_(materials)
        , modes_(modes)
        , canEdit_(canEdit)
    {
        createControls();
        fillFromPoint(p_);
        WindowState::attach(this, "dlg.edit_curve",
                            wxSize(620, 620), wxSize(560, 520));
        HelpManager::bindF1(this, "curves");
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* grid = new wxFlexGridSizer(8, 2, 8, 8);
        grid->AddGrowableCol(1, 1);

        grid->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                  0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        materialChoice_->SetToolTip("Марка стали, для которой получена точка.");
        grid->Add(materialChoice_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Режим отпуска:"),
                  0, wxALIGN_CENTER_VERTICAL);
        modeChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : modes_)
            modeChoice_->Append(wxString::FromUTF8(m.name));
        modeChoice_->SetToolTip("Вид отпуска: низкий, средний, высокий. "
                                "В карточке рецепта общая кривая строится по всем "
                                "режимам марки; режим нужен для группировки точек.");
        grid->Add(modeChoice_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Температура, °C:"),
                  0, wxALIGN_CENTER_VERTICAL);
        tempCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 0, 1260, 0);
        tempCtrl_->SetToolTip("Температура отпуска, °C. По этой оси строится график.");
        grid->Add(tempCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Твёрдость, HRC:"),
                  0, wxALIGN_CENTER_VERTICAL);
        hardCtrl_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
                                         wxDefaultPosition, wxDefaultSize,
                                         wxSP_ARROW_KEYS, 0.0, 70.0, 0.0, 0.5);
        hardCtrl_->SetDigits(1);
        hardCtrl_->SetToolTip("Твёрдость после отпуска при этой температуре, HRC.");
        grid->Add(hardCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Диапазон HRC от:"),
                  0, wxALIGN_CENTER_VERTICAL);
        hardMinCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                      wxDefaultPosition, wxDefaultSize,
                                      wxSP_ARROW_KEYS, 0, 70, 0);
        hardMinCtrl_->SetToolTip("Справочный разброс твёрдости для этой температуры. "
                                 "0 в обоих полях = разброс не задан.");
        grid->Add(hardMinCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Диапазон HRC до:"),
                  0, wxALIGN_CENTER_VERTICAL);
        hardMaxCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                      wxDefaultPosition, wxDefaultSize,
                                      wxSP_ARROW_KEYS, 0, 70, 0);
        grid->Add(hardMaxCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Выдержка, ч:"),
                  0, wxALIGN_CENTER_VERTICAL);
        holdCtrl_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
                                         wxDefaultPosition, wxDefaultSize,
                                         wxSP_ARROW_KEYS, 0.0, 100.0, 0.0, 0.5);
        holdCtrl_->SetDigits(1);
        holdCtrl_->SetToolTip("Выдержка отпуска, ч. 0 = не указана.");
        grid->Add(holdCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Сечение, мм:"),
                  0, wxALIGN_CENTER_VERTICAL);
        sectionCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                      wxDefaultPosition, wxDefaultSize,
                                      wxSP_ARROW_KEYS, 0, 500, 0);
        sectionCtrl_->SetToolTip("Сечение образца, на котором получена точка, мм. "
                                 "0 = не указано.");
        grid->Add(sectionCtrl_, 0);

        v->Add(grid, 0, wxEXPAND | wxALL, 12);

        wxStaticBoxSizer* quenchBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Условия закалки");
        quenchCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                     wxDefaultPosition, wxSize(-1, 40),
                                     wxTE_MULTILINE);
        quenchCtrl_->SetToolTip("При каких условиях получена точка: среда и температура "
                                "закалки, например «масло, 830-860 °C».");
        quenchBox->Add(quenchCtrl_, 1, wxEXPAND | wxALL, 6);
        v->Add(quenchBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        wxStaticBoxSizer* noteBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Примечание");
        notesField_ = new NotesField(this, wxSize(-1, 120));
        noteBox->Add(notesField_, 1, wxEXPAND | wxALL, 6);
        v->Add(noteBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        if (canEdit_) {
            v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
            Bind(wxEVT_BUTTON, &EditCurvePointDialog::onOk, this, wxID_OK);
            tempCtrl_->SetFocus();
        } else {
            wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
            h->AddStretchSpacer();
            wxButton* close = new wxButton(this, wxID_CANCEL, "Закрыть");
            h->Add(close, 0);
            v->Add(h, 0, wxEXPAND | wxALL, 8);

            quenchCtrl_->SetEditable(false);
            notesField_->setReadOnly(true);
            materialChoice_->Enable(false);
            modeChoice_->Enable(false);
            tempCtrl_->Enable(false);
            hardCtrl_->Enable(false);
            hardMinCtrl_->Enable(false);
            hardMaxCtrl_->Enable(false);
            holdCtrl_->Enable(false);
            sectionCtrl_->Enable(false);
        }

        SetSizer(v);
    }

    void fillFromPoint(const CurvePoint& p) {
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

        tempCtrl_->SetValue(p.temp);
        hardCtrl_->SetValue(p.hardness);
        hardMinCtrl_->SetValue(p.hard_min);
        hardMaxCtrl_->SetValue(p.hard_max);
        holdCtrl_->SetValue(p.hold_h);
        sectionCtrl_->SetValue(p.section_mm);
        quenchCtrl_->SetValue(wxString::FromUTF8(p.quench));
        notesField_->setNote(wxString::FromUTF8(p.notes));
    }

    int currentMaterialId() const {
        const int sel = materialChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(materials_.size())) return 0;
        return materials_[sel].id;
    }

    int currentModeId() const {
        const int sel = modeChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(modes_.size())) return 0;
        return modes_[sel].id;
    }

    void onOk(wxCommandEvent&) {
        const int matId = currentMaterialId();
        if (matId == 0) {
            wxMessageBox("Выберите материал.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            materialChoice_->SetFocus();
            return;
        }
        const int modeId = currentModeId();
        if (modeId == 0) {
            wxMessageBox("Выберите режим отпуска: без него точка не попадёт "
                         "на график.", "Ошибка", wxOK | wxICON_WARNING, this);
            modeChoice_->SetFocus();
            return;
        }

        const int temp = tempCtrl_->GetValue();
        if (temp <= 0) {
            wxMessageBox("Укажите температуру отпуска, °C.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            tempCtrl_->SetFocus();
            return;
        }

        const double hardness = hardCtrl_->GetValue();
        if (hardness <= 0.0) {
            wxMessageBox("Укажите твёрдость при этой температуре, HRC.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            hardCtrl_->SetFocus();
            return;
        }

        int hmin = hardMinCtrl_->GetValue();
        int hmax = hardMaxCtrl_->GetValue();
        if (hmin > 0 && hmax > 0 && hmin > hmax) {
            const int answer = wxMessageBox(
                wxString::Format("Диапазон HRC: «от» (%d) больше, чем «до» (%d).\n"
                                 "Поменять местами?", hmin, hmax),
                "Диапазон твёрдости", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
            if (answer != wxYES) return;
            std::swap(hmin, hmax);
            hardMinCtrl_->SetValue(hmin);
            hardMaxCtrl_->SetValue(hmax);
        }

        p_.material_id = matId;
        p_.mode_id     = modeId;
        p_.temp        = temp;
        p_.hardness    = hardness;
        p_.hard_min    = hmin;
        p_.hard_max    = hmax;
        p_.hold_h      = holdCtrl_->GetValue();
        p_.section_mm  = sectionCtrl_->GetValue();
        p_.quench      = quenchCtrl_->GetValue().utf8_string();
        p_.notes       = notesField_->note().utf8_string();

        EndModal(wxID_OK);
    }

    CurvePoint&                  p_;
    const std::vector<Material>& materials_;
    const std::vector<Mode>&     modes_;
    bool                         canEdit_;

    wxChoice*         materialChoice_ = nullptr;
    wxChoice*         modeChoice_ = nullptr;
    wxSpinCtrl*       tempCtrl_ = nullptr;
    wxSpinCtrlDouble* hardCtrl_ = nullptr;
    wxSpinCtrl*       hardMinCtrl_ = nullptr;
    wxSpinCtrl*       hardMaxCtrl_ = nullptr;
    wxSpinCtrlDouble* holdCtrl_ = nullptr;
    wxSpinCtrl*       sectionCtrl_ = nullptr;
    wxTextCtrl*       quenchCtrl_ = nullptr;
    NotesField*       notesField_ = nullptr;
};

} // namespace

// ============================================================
//  CurveDialog
// ============================================================
CurveDialog::CurveDialog(wxWindow* parent,
                         CurveRepository&    repo,
                         MaterialRepository& materials,
                         ModeRepository&     modes,
                         bool canEdit)
    : wxDialog(parent, wxID_ANY, "Точки отпуска",
               wxDefaultPosition, wxSize(1200, 640),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materials_(materials)
    , modes_(modes)
    , canEdit_(canEdit)
{
    materials.listVisible(materialList_);
    modes.listVisible(modeList_);

    createControls();
    reloadList();
    WindowState::attach(this, "dlg.curves",
                        wxSize(1200, 640), wxSize(760, 420));
    HelpManager::bindF1(this, "curves");
}

void CurveDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Фильтры ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    materialFilter_ = new wxChoice(this, wxID_ANY);
    materialFilter_->Append("Все");
    for (const auto& m : materialList_)
        materialFilter_->Append(wxString::FromUTF8(m.name));
    materialFilter_->SetSelection(0);
    filterRow->Add(materialFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Режим отпуска:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    modeFilter_ = new wxChoice(this, wxID_ANY);
    modeFilter_->Append("Все");
    for (const auto& m : modeList_)
        modeFilter_->Append(wxString::FromUTF8(m.name));
    modeFilter_->SetSelection(0);
    filterRow->Add(modeFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);

    countLabel_ = new wxStaticText(this, wxID_ANY, "");
    filterRow->Add(countLabel_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(filterRow, 0, wxEXPAND | wxALL, 8);

    // --- Таблица точек ---
    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip(canEdit_
        ? "Точки «температура отпуска - твёрдость». Двойной клик - редактирование."
        : "Точки «температура отпуска - твёрдость». Двойной клик - просмотр.");
    list_->AppendColumn("Материал",     wxLIST_FORMAT_LEFT, 110);
    list_->AppendColumn("Режим",        wxLIST_FORMAT_LEFT, 150);
    list_->AppendColumn("°C",           wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("HRC",          wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Диапазон",     wxLIST_FORMAT_CENTER, 90);
    list_->AppendColumn("Выдержка, ч",  wxLIST_FORMAT_RIGHT, 85);
    list_->AppendColumn("Сечение, мм",  wxLIST_FORMAT_RIGHT, 85);
    list_->AppendColumn("Закалка",      wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Примечание",   wxLIST_FORMAT_LEFT, 240);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    // --- Кнопки ---
    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_    = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_   = new wxButton(this, wxID_ANY, "Изменить");
    btnRemove_ = new wxButton(this, wxID_ANY, "Удалить");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnAdd_->SetToolTip("Добавить точку «температура - твёрдость».");
    btnEdit_->SetToolTip("Изменить выбранную точку.");
    btnRemove_->SetToolTip("Удалить точку по-настоящему (с подтверждением). "
                           "Карты и рецепты на точки не ссылаются, "
                           "поэтому удаление безопасно.");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,  0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &CurveDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &CurveDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &CurveDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &CurveDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_CHOICE, &CurveDialog::onFilterChanged, this, materialFilter_->GetId());
    Bind(wxEVT_CHOICE, &CurveDialog::onFilterChanged, this, modeFilter_->GetId());
    Bind(wxEVT_LIST_ITEM_SELECTED,   &CurveDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &CurveDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &CurveDialog::onItemActivated,    this, list_->GetId());

    updateButtons();

    if (!canEdit_) {
        const wxString tip = "Только администратор может менять справочники.";
        btnAdd_->SetToolTip(tip);
        btnEdit_->SetToolTip(tip);
        btnRemove_->SetToolTip(tip);
    }
}

void CurveDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить точки отпуска:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applyFilter();
}

void CurveDialog::applyFilter() {
    const int matSel = materialFilter_->GetSelection();
    const int modeSel = modeFilter_->GetSelection();

    const int matId = (matSel > 0 && matSel <= static_cast<int>(materialList_.size()))
                      ? materialList_[matSel - 1].id : 0;
    const int modeId = (modeSel > 0 && modeSel <= static_cast<int>(modeList_.size()))
                       ? modeList_[modeSel - 1].id : 0;

    filtered_.clear();
    for (const auto& p : items_) {
        if (matId > 0 && p.material_id != matId) continue;
        if (modeId > 0 && p.mode_id != modeId) continue;
        filtered_.push_back(p);
    }

    // Порядок: материал, затем режим, затем температура
    std::sort(filtered_.begin(), filtered_.end(),
              [this](const CurvePoint& a, const CurvePoint& b) {
        const wxString an = materialName(a.material_id);
        const wxString bn = materialName(b.material_id);
        const int cmpName = an.compare(bn);
        if (cmpName != 0) return cmpName < 0;
        if (a.mode_id != b.mode_id) return a.mode_id < b.mode_id;
        return a.temp < b.temp;
    });

    fillList();
    updateButtons();
}

wxString CurveDialog::materialName(int id) const {
    for (const auto& m : materialList_)
        if (m.id == id) return wxString::FromUTF8(m.name);
    return wxString("(не найдено)");
}

wxString CurveDialog::modeName(int id) const {
    for (const auto& m : modeList_)
        if (m.id == id) return wxString::FromUTF8(m.name);
    return wxString("(не найдено)");
}

void CurveDialog::fillList() {
    list_->DeleteAllItems();

    long row = 0;
    for (const auto& p : filtered_) {
        long id = list_->InsertItem(row, materialName(p.material_id));
        list_->SetItem(id, 1, modeName(p.mode_id));
        list_->SetItem(id, 2, wxString::Format("%d", p.temp));
        list_->SetItem(id, 3, wxString::Format("%.1f", p.hardness));
        list_->SetItem(id, 4, (p.hard_min > 0 || p.hard_max > 0)
                              ? wxString::Format("%d-%d", p.hard_min, p.hard_max)
                              : wxString("-"));
        list_->SetItem(id, 5, p.hold_h > 0.0
                              ? wxString::Format("%.1f", p.hold_h) : wxString("-"));
        list_->SetItem(id, 6, p.section_mm > 0
                              ? wxString::Format("%d", p.section_mm) : wxString("-"));
        list_->SetItem(id, 7, wxString::FromUTF8(p.quench));

        wxString notes = wxString::FromUTF8(p.notes);
        notes.Replace("\r\n", " ");
        notes.Replace("\n", " ");
        list_->SetItem(id, 8, notes.length() > 60 ? notes.Left(60) + "..." : notes);

        ++row;
    }

    countLabel_->SetLabel(filtered_.size() == items_.size()
        ? wxString::Format("Точек: %d", static_cast<int>(items_.size()))
        : wxString::Format("Точек: %d из %d",
                           static_cast<int>(filtered_.size()),
                           static_cast<int>(items_.size())));
}

void CurveDialog::updateButtons() {
    CurvePoint* p = selectedPoint();
    const bool has = (p != nullptr);

    btnAdd_->Enable(canEdit_);
    btnEdit_->Enable(canEdit_ && has);
    btnRemove_->Enable(canEdit_ && has);
}

CurvePoint* CurveDialog::selectedPoint() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

int CurveDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return 0;
    return filtered_[sel].id;
}

// Выделить точку по id после перезагрузки списка и прокрутить к ней.
// Строки в list_ идут в том же порядке, что и filtered_.
void CurveDialog::selectById(int id, bool focus) {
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

// Поиск дубля: та же марка, режим и температура (кроме изменяемой точки)
static const CurvePoint* findSameTemp(const std::vector<CurvePoint>& all,
                                      int materialId, int modeId, int temp,
                                      int exceptId) {
    for (const auto& p : all) {
        if (p.id == exceptId) continue;
        if (p.material_id == materialId && p.mode_id == modeId && p.temp == temp)
            return &p;
    }
    return nullptr;
}

void CurveDialog::onAdd(wxCommandEvent&) {
    if (!canEdit_) return;

    CurvePoint p;
    // Если включён фильтр по марке - подставляем её сразу
    const int matSel = materialFilter_->GetSelection();
    if (matSel > 0 && matSel <= static_cast<int>(materialList_.size()))
        p.material_id = materialList_[matSel - 1].id;
    const int modeSel = modeFilter_->GetSelection();
    if (modeSel > 0 && modeSel <= static_cast<int>(modeList_.size()))
        p.mode_id = modeList_[modeSel - 1].id;

    EditCurvePointDialog dlg(this, p, true, materialList_, modeList_, true);
    if (dlg.ShowModal() != wxID_OK) return;

    const CurvePoint* dup = findSameTemp(items_, p.material_id, p.mode_id, p.temp, 0);
    if (dup) {
        const int answer = wxMessageBox(
            wxString::Format("Для марки %s и режима %s уже есть точка %d °C.\n"
                             "Добавить ещё одну? Кривая будет считаться по двум точкам "
                             "с одной температурой непредсказуемо.",
                             materialName(p.material_id), modeName(p.mode_id), p.temp),
            "Дубликат температуры", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
        if (answer != wxYES) return;
    }

    // Новая точка - пользовательская и подтверждённая
    p.src = 0;
    p.src_name = wxString("Пользовательская").utf8_string();
    p.status = "active";

    if (!repo_.insert(p)) {
        wxMessageBox("Не удалось добавить точку:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::CurveChanged,
        wxString::Format("Добавлена: ID %d, %s / %s, %d °C, %.1f HRC",
            p.id, materialName(p.material_id), modeName(p.mode_id),
            p.temp, p.hardness));

    reloadList();
    // Выделяем только что созданную точку
    selectById(p.id, true);
}

void CurveDialog::onEdit(wxCommandEvent&) {
    CurvePoint* p = selectedPoint();
    if (!canEdit_ || !p) return;

    const int keepId = p->id;   // id при правке не меняется: по нему и вернёмся
    const CurvePoint before = *p;
    CurvePoint copy = *p;

    EditCurvePointDialog dlg(this, copy, false, materialList_, modeList_, true);
    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }

    const CurvePoint* dup = findSameTemp(items_, copy.material_id, copy.mode_id,
                                         copy.temp, copy.id);
    if (dup) {
        const int answer = wxMessageBox(
            wxString::Format("Для марки %s и режима %s уже есть точка %d °C.\n"
                             "Сохранить две точки с одной температурой?",
                             materialName(copy.material_id), modeName(copy.mode_id),
                             copy.temp),
            "Дубликат температуры", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
        if (answer != wxYES) return;
    }

    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить точку:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    wxString ch;
    if (before.material_id != copy.material_id)
        ch += wxString::Format("Материал: '%s' -> '%s'; ",
                               materialName(before.material_id),
                               materialName(copy.material_id));
    if (before.mode_id != copy.mode_id)
        ch += wxString::Format("Режим: '%s' -> '%s'; ",
                               modeName(before.mode_id), modeName(copy.mode_id));
    EventLog::diff("Температура", before.temp, copy.temp, ch);
    EventLog::diff("Твёрдость", before.hardness, copy.hardness, ch);
    EventLog::diff("HRC от", before.hard_min, copy.hard_min, ch);
    EventLog::diff("HRC до", before.hard_max, copy.hard_max, ch);
    EventLog::diff("Выдержка, ч", before.hold_h, copy.hold_h, ch);
    EventLog::diff("Сечение, мм", before.section_mm, copy.section_mm, ch);
    EventLog::diff("Закалка", before.quench, copy.quench, ch);
    EventLog::diff("Примечание", before.notes, copy.notes, ch);

    if (!ch.IsEmpty())
        EventLog::write(EventType::CurveChanged,
            wxString::Format("Изменена: ID %d, %s / %s, %d °C: %s",
                copy.id, materialName(copy.material_id), modeName(copy.mode_id),
                copy.temp, ch));

    reloadList();
    // Возвращаемся на ту же строку: температура могла измениться, id тот же
    selectById(keepId, true);
}

void CurveDialog::onRemove(wxCommandEvent&) {
    CurvePoint* p = selectedPoint();
    if (!canEdit_ || !p) return;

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

    const int answer = wxMessageBox(
        wxString::Format("Удалить точку «%s / %s, %d °C, %.1f HRC»?\n\n"
                         "Точка исчезнет из графика на вкладке «Точки» и из расчёта "
                         "температуры. Восстановить её можно только вручную.",
                         materialName(p->material_id), modeName(p->mode_id),
                         p->temp, p->hardness),
        "Удаление точки", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (answer != wxYES) return;

    const int id = p->id;
    const wxString mat = materialName(p->material_id);
    const wxString mode = modeName(p->mode_id);
    const int temp = p->temp;

    if (!repo_.remove(id)) {
        wxMessageBox("Не удалось удалить точку:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::CurveChanged,
        wxString::Format("Удалена: ID %d, %s / %s, %d °C", id, mat, mode, temp));

    reloadList();
    selectById(neighborId, true);
}

void CurveDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void CurveDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void CurveDialog::onFilterChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilter();
    // Фокус оставляем в списке фильтров: оператор продолжает выбирать
    selectById(keepId, false);
}

void CurveDialog::onItemActivated(wxListEvent&) {
    CurvePoint* p = selectedPoint();
    if (!p) return;

    if (canEdit_) {
        wxCommandEvent dummy;
        onEdit(dummy);
        return;
    }

    // Просмотр: форма только для чтения
    CurvePoint copy = *p;
    EditCurvePointDialog dlg(this, copy, false, materialList_, modeList_, false);
    dlg.ShowModal();
}
