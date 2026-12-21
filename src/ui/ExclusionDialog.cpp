#include "ui/ExclusionDialog.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <wx/combobox.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: одна запрещённая зона.
//  canEdit = false — просмотр: поля только для чтения, кнопка «Закрыть».
// ============================================================
namespace {

class EditExclusionDialog : public wxDialog {
public:
    EditExclusionDialog(wxWindow* parent, Exclusion& e, bool isNew,
                        const std::vector<Material>& materials,
                        const std::vector<Mode>& modes,
                        bool canEdit)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новая запрещённая зона"
                         : (canEdit ? "Запрещённая зона"
                                    : "Запрещённая зона (просмотр)"),
                   wxDefaultPosition, wxSize(700, 620),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , e_(e)
        , materials_(materials)
        , modes_(modes)
        , canEdit_(canEdit)
    {
        createControls();
        fillFromExclusion(e_);
        WindowState::attach(this, "dlg.edit_exclusion",
                            wxSize(700, 620), wxSize(600, 520));
        HelpManager::bindF1(this, "exclusions");
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* grid = new wxFlexGridSizer(5, 2, 8, 8);
        grid->AddGrowableCol(1, 1);

        grid->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                  0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        materialChoice_->SetToolTip("Марка стали, для которой действует предупреждение.");
        grid->Add(materialChoice_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Режим отпуска:"),
                  0, wxALIGN_CENTER_VERTICAL);
        modeChoice_ = new wxChoice(this, wxID_ANY);
        modeChoice_->Append("(вся марка)");
        for (const auto& m : modes_)
            modeChoice_->Append(wxString::FromUTF8(m.name));
        modeChoice_->SetToolTip("Для какого вида отпуска действует зона. "
                                "«(вся марка)» — при любом режиме.");
        grid->Add(modeChoice_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Температура от, °C:"),
                  0, wxALIGN_CENTER_VERTICAL);
        fromCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 0, 1260, 0);
        grid->Add(fromCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Температура до, °C:"),
                  0, wxALIGN_CENTER_VERTICAL);
        toCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                 wxDefaultPosition, wxDefaultSize,
                                 wxSP_ARROW_KEYS, 0, 1260, 0);
        grid->Add(toCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Вид:"),
                  0, wxALIGN_CENTER_VERTICAL);
        kindCtrl_ = new wxComboBox(this, wxID_ANY, "", wxDefaultPosition,
                                   wxDefaultSize, 0, nullptr, wxCB_DROPDOWN);
        kindCtrl_->Append("Жёсткий запрет");
        kindCtrl_->Append("Условное ограничение (не запрет)");
        kindCtrl_->Append("Особый случай (не запрет)");
        kindCtrl_->SetToolTip("Насколько это строго. Текст свободный, список — подсказка. "
                              "Зона всё равно ничего не блокирует, только предупреждает.");
        grid->Add(kindCtrl_, 1, wxEXPAND);

        v->Add(grid, 0, wxEXPAND | wxALL, 12);

        wxStaticBoxSizer* warnBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Предупреждение оператору");
        warningCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                      wxDefaultPosition, wxSize(-1, 90),
                                      wxTE_MULTILINE);
        warningCtrl_->SetToolTip("Этот текст увидит оператор на вкладке «Точки», "
                                 "если расчётная температура попадёт в зону. "
                                 "Кнопка «Вставить в шаг» добавит его в примечание рецепта.");
        warnBox->Add(warningCtrl_, 1, wxEXPAND | wxALL, 6);
        v->Add(warnBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        wxStaticBoxSizer* srcBox =
            new wxStaticBoxSizer(wxVERTICAL, this, "Источник");
        wxFlexGridSizer* srcGrid = new wxFlexGridSizer(2, 2, 6, 6);
        srcGrid->AddGrowableCol(1, 1);

        srcGrid->Add(new wxStaticText(srcBox->GetStaticBox(), wxID_ANY, "Достоверность:"),
                     0, wxALIGN_CENTER_VERTICAL);
        trustCtrl_ = new wxTextCtrl(srcBox->GetStaticBox(), wxID_ANY);
        trustCtrl_->SetToolTip("Насколько источнику можно верить: «Подтверждено файлами "
                               "проекта», «ОЦЕНКА (аналогия)» и т.п.");
        srcGrid->Add(trustCtrl_, 1, wxEXPAND);

        srcGrid->Add(new wxStaticText(srcBox->GetStaticBox(), wxID_ANY, "Источник:"),
                     0, wxALIGN_CENTER_VERTICAL);
        sourceCtrl_ = new wxTextCtrl(srcBox->GetStaticBox(), wxID_ANY);
        sourceCtrl_->SetToolTip("Откуда взято ограничение: файл, справочник, примечание.");
        srcGrid->Add(sourceCtrl_, 1, wxEXPAND);

        srcBox->Add(srcGrid, 1, wxEXPAND | wxALL, 6);
        v->Add(srcBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        if (canEdit_) {
            v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
            Bind(wxEVT_BUTTON, &EditExclusionDialog::onOk, this, wxID_OK);
            fromCtrl_->SetFocus();
        } else {
            wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
            h->AddStretchSpacer();
            wxButton* close = new wxButton(this, wxID_CANCEL, "Закрыть");
            h->Add(close, 0);
            v->Add(h, 0, wxEXPAND | wxALL, 8);

            warningCtrl_->SetEditable(false);
            trustCtrl_->SetEditable(false);
            sourceCtrl_->SetEditable(false);
            materialChoice_->Enable(false);
            modeChoice_->Enable(false);
            fromCtrl_->Enable(false);
            toCtrl_->Enable(false);
            kindCtrl_->Enable(false);
        }

        SetSizer(v);
    }

    void fillFromExclusion(const Exclusion& e) {
        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == e.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        modeChoice_->SetSelection(0);   // (вся марка)
        if (e.mode_id > 0) {
            for (size_t i = 0; i < modes_.size(); ++i)
                if (modes_[i].id == e.mode_id) {
                    modeChoice_->SetSelection(static_cast<int>(i) + 1);
                    break;
                }
        }

        fromCtrl_->SetValue(e.temp_from);
        toCtrl_->SetValue(e.temp_to);
        kindCtrl_->SetValue(wxString::FromUTF8(e.kind));
        warningCtrl_->SetValue(wxString::FromUTF8(e.warning));
        trustCtrl_->SetValue(wxString::FromUTF8(e.trust));
        sourceCtrl_->SetValue(wxString::FromUTF8(e.source));
    }

    int currentMaterialId() const {
        const int sel = materialChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(materials_.size())) return 0;
        return materials_[sel].id;
    }

    int currentModeId() const {
        const int sel = modeChoice_->GetSelection();
        if (sel <= 0) return 0;
        if (sel - 1 >= static_cast<int>(modes_.size())) return 0;
        return modes_[sel - 1].id;
    }

    void onOk(wxCommandEvent&) {
        const int matId = currentMaterialId();
        if (matId == 0) {
            wxMessageBox("Выберите материал.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            materialChoice_->SetFocus();
            return;
        }

        int from = fromCtrl_->GetValue();
        int to = toCtrl_->GetValue();
        if (from <= 0 || to <= 0) {
            wxMessageBox("Укажите обе границы зоны, °C.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            fromCtrl_->SetFocus();
            return;
        }
        if (from > to) {
            const int answer = wxMessageBox(
                wxString::Format("«От» (%d) больше, чем «до» (%d).\n"
                                 "Поменять местами?", from, to),
                "Границы зоны", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
            if (answer != wxYES) return;
            std::swap(from, to);
            fromCtrl_->SetValue(from);
            toCtrl_->SetValue(to);
        }

        wxString warning = warningCtrl_->GetValue().Trim().Trim(false);
        if (warning.IsEmpty()) {
            wxMessageBox("Напишите текст предупреждения: именно его увидит оператор.",
                         "Ошибка", wxOK | wxICON_WARNING, this);
            warningCtrl_->SetFocus();
            return;
        }

        e_.material_id = matId;
        e_.mode_id     = currentModeId();
        e_.temp_from   = from;
        e_.temp_to     = to;
        e_.kind        = kindCtrl_->GetValue().Trim().Trim(false).utf8_string();
        e_.warning     = warning.utf8_string();
        e_.trust       = trustCtrl_->GetValue().Trim().Trim(false).utf8_string();
        e_.source      = sourceCtrl_->GetValue().Trim().Trim(false).utf8_string();

        EndModal(wxID_OK);
    }

    Exclusion&                   e_;
    const std::vector<Material>& materials_;
    const std::vector<Mode>&     modes_;
    bool                         canEdit_;

    wxChoice*   materialChoice_ = nullptr;
    wxChoice*   modeChoice_ = nullptr;
    wxSpinCtrl* fromCtrl_ = nullptr;
    wxSpinCtrl* toCtrl_ = nullptr;
    wxComboBox* kindCtrl_ = nullptr;
    wxTextCtrl* warningCtrl_ = nullptr;
    wxTextCtrl* trustCtrl_ = nullptr;
    wxTextCtrl* sourceCtrl_ = nullptr;
};

} // namespace

// ============================================================
//  ExclusionDialog
// ============================================================
ExclusionDialog::ExclusionDialog(wxWindow* parent,
                                 ExclusionRepository& repo,
                                 MaterialRepository&  materials,
                                 ModeRepository&      modes,
                                 bool canEdit)
    : wxDialog(parent, wxID_ANY, "Запрещённые зоны",
               wxDefaultPosition, wxSize(1240, 560),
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
    WindowState::attach(this, "dlg.exclusions",
                        wxSize(1240, 560), wxSize(760, 420));
    HelpManager::bindF1(this, "exclusions");
}

void ExclusionDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip(canEdit_
        ? "Зоны температур отпуска, в которых оператора предупреждают. "
          "Двойной клик - редактирование."
        : "Зоны температур отпуска, в которых оператора предупреждают. "
          "Двойной клик - просмотр.");
    list_->AppendColumn("Материал",        wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Режим",           wxLIST_FORMAT_LEFT, 150);
    list_->AppendColumn("От, °C",          wxLIST_FORMAT_RIGHT, 70);
    list_->AppendColumn("До, °C",          wxLIST_FORMAT_RIGHT, 70);
    list_->AppendColumn("Вид",             wxLIST_FORMAT_LEFT, 210);
    list_->AppendColumn("Предупреждение",  wxLIST_FORMAT_LEFT, 400);
    list_->AppendColumn("Достоверность",   wxLIST_FORMAT_LEFT, 190);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnAdd_    = new wxButton(this, wxID_ANY, "Добавить");
    btnEdit_   = new wxButton(this, wxID_ANY, "Изменить");
    btnRemove_ = new wxButton(this, wxID_ANY, "Удалить");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnAdd_->SetToolTip("Добавить запрещённую зону для марки.");
    btnEdit_->SetToolTip("Изменить выбранную зону.");
    btnRemove_->SetToolTip("Удалить зону по-настоящему (с подтверждением). "
                           "На неё никто не ссылается, поэтому удаление безопасно.");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 6);
    h->AddStretchSpacer();
    h->Add(btnClose_,  0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ExclusionDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &ExclusionDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &ExclusionDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &ExclusionDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &ExclusionDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &ExclusionDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &ExclusionDialog::onItemActivated,    this, list_->GetId());

    updateButtons();

    if (!canEdit_) {
        const wxString tip = "Только администратор может менять справочники.";
        btnAdd_->SetToolTip(tip);
        btnEdit_->SetToolTip(tip);
        btnRemove_->SetToolTip(tip);
    }
}

void ExclusionDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить запрещённые зоны:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }

    std::sort(items_.begin(), items_.end(), [this](const Exclusion& a, const Exclusion& b) {
        const wxString an = materialName(a.material_id);
        const wxString bn = materialName(b.material_id);
        const int cmp = an.compare(bn);
        if (cmp != 0) return cmp < 0;
        if (a.temp_from != b.temp_from) return a.temp_from < b.temp_from;
        return a.mode_id < b.mode_id;
    });

    fillList();
    updateButtons();
}

wxString ExclusionDialog::materialName(int id) const {
    for (const auto& m : materialList_)
        if (m.id == id) return wxString::FromUTF8(m.name);
    return wxString("(не найдено)");
}

wxString ExclusionDialog::modeName(int id) const {
    if (id <= 0) return wxString("(вся марка)");
    for (const auto& m : modeList_)
        if (m.id == id) return wxString::FromUTF8(m.name);
    return wxString("(не найдено)");
}

void ExclusionDialog::fillList() {
    list_->DeleteAllItems();

    long row = 0;
    for (const auto& e : items_) {
        long id = list_->InsertItem(row, materialName(e.material_id));
        list_->SetItem(id, 1, modeName(e.mode_id));
        list_->SetItem(id, 2, wxString::Format("%d", e.temp_from));
        list_->SetItem(id, 3, wxString::Format("%d", e.temp_to));
        list_->SetItem(id, 4, wxString::FromUTF8(e.kind));

        wxString warning = wxString::FromUTF8(e.warning);
        warning.Replace("\r\n", " ");
        warning.Replace("\n", " ");
        list_->SetItem(id, 5, warning.length() > 80
                              ? warning.Left(80) + "..." : warning);

        list_->SetItem(id, 6, wxString::FromUTF8(e.trust));

        ++row;
    }
}

void ExclusionDialog::updateButtons() {
    Exclusion* e = selectedExclusion();
    const bool has = (e != nullptr);

    btnAdd_->Enable(canEdit_);
    btnEdit_->Enable(canEdit_ && has);
    btnRemove_->Enable(canEdit_ && has);
}

Exclusion* ExclusionDialog::selectedExclusion() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

int ExclusionDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return 0;
    return items_[sel].id;
}

// Выделить зону по id после перезагрузки списка и прокрутить к ней.
// Строки в list_ идут в том же порядке, что и items_.
void ExclusionDialog::selectById(int id, bool focus) {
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

void ExclusionDialog::onAdd(wxCommandEvent&) {
    if (!canEdit_) return;

    Exclusion e;
    EditExclusionDialog dlg(this, e, true, materialList_, modeList_, true);
    if (dlg.ShowModal() != wxID_OK) return;

    if (!repo_.insert(e)) {
        wxMessageBox("Не удалось добавить зону:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::ExclusionChanged,
        wxString::Format("Добавлена: ID %d, %s / %s, %d-%d °C",
            e.id, materialName(e.material_id), modeName(e.mode_id),
            e.temp_from, e.temp_to));

    reloadList();
    // Выделяем только что созданную зону
    selectById(e.id, true);
}

void ExclusionDialog::onEdit(wxCommandEvent&) {
    Exclusion* e = selectedExclusion();
    if (!canEdit_ || !e) return;

    const int keepId = e->id;   // id при правке не меняется: по нему и вернёмся
    const Exclusion before = *e;
    Exclusion copy = *e;

    EditExclusionDialog dlg(this, copy, false, materialList_, modeList_, true);
    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }

    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить зону:\n" +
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
    EventLog::diff("От, °C", before.temp_from, copy.temp_from, ch);
    EventLog::diff("До, °C", before.temp_to, copy.temp_to, ch);
    EventLog::diff("Вид", before.kind, copy.kind, ch);
    EventLog::diff("Предупреждение", before.warning, copy.warning, ch);
    EventLog::diff("Достоверность", before.trust, copy.trust, ch);
    EventLog::diff("Источник", before.source, copy.source, ch);

    if (!ch.IsEmpty())
        EventLog::write(EventType::ExclusionChanged,
            wxString::Format("Изменена: ID %d, %s, %d-%d °C: %s",
                copy.id, materialName(copy.material_id),
                copy.temp_from, copy.temp_to, ch));

    reloadList();
    // Возвращаемся на ту же строку: границы могли измениться, id тот же
    selectById(keepId, true);
}

void ExclusionDialog::onRemove(wxCommandEvent&) {
    Exclusion* e = selectedExclusion();
    if (!canEdit_ || !e) return;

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
        wxString::Format("Удалить зону «%s, %d-%d °C, %s»?\n\n"
                         "Предупреждение перестанет показываться на вкладке «Точки».",
                         materialName(e->material_id), e->temp_from, e->temp_to,
                         wxString::FromUTF8(e->kind)),
        "Удаление зоны", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
    if (answer != wxYES) return;

    const int id = e->id;
    const wxString mat = materialName(e->material_id);
    const int from = e->temp_from;
    const int to = e->temp_to;

    if (!repo_.remove(id)) {
        wxMessageBox("Не удалось удалить зону:\n" +
                     wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }

    EventLog::write(EventType::ExclusionChanged,
        wxString::Format("Удалена: ID %d, %s, %d-%d °C", id, mat, from, to));

    reloadList();
    selectById(neighborId, true);
}

void ExclusionDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void ExclusionDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void ExclusionDialog::onItemActivated(wxListEvent&) {
    Exclusion* e = selectedExclusion();
    if (!e) return;

    if (canEdit_) {
        wxCommandEvent dummy;
        onEdit(dummy);
        return;
    }

    // Просмотр: форма только для чтения
    Exclusion copy = *e;
    EditExclusionDialog dlg(this, copy, false, materialList_, modeList_, false);
    dlg.ShowModal();
}
