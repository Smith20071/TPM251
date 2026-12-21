#include "ui/ModeDialog.h"
#include "ui/NotesView.h"
#include "services/EventLog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <algorithm>

// ============================================================
//  Вспомогательный диалог: редактирование одной записи
// ============================================================
namespace {

class EditModeDialog : public wxDialog {
public:
    EditModeDialog(wxWindow* parent, Mode& m, bool isNew)
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый режим" : "Редактирование режима",
                   wxDefaultPosition, wxSize(460, 340),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
        , m_(m)
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* grid = new wxFlexGridSizer(4, 2, 8, 8);
        grid->AddGrowableCol(1, 1);
        grid->AddGrowableRow(3, 1);   // «Примечание» тянется вместе с окном

        grid->Add(new wxStaticText(this, wxID_ANY, "Название:"),
                  0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(m_.name));
        grid->Add(nameCtrl_, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, "Порядок:"),
                  0, wxALIGN_CENTER_VERTICAL);
        sortCtrl_ = new wxSpinCtrl(this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 0, 9999, m_.sort_order);
        grid->Add(sortCtrl_, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, "Закладка «Точки»:"),
                  0, wxALIGN_CENTER_VERTICAL);
        extraTabCtrl_ = new wxCheckBox(this, wxID_ANY, "показывать график отпуска");
        extraTabCtrl_->SetValue(m_.extra_tab == 1);
        extraTabCtrl_->SetToolTip(
            "Включает в карточке рецепта закладку «Точки»: график "
            "«температура отпуска - твёрдость», расчёт температуры по целевой "
            "твёрдости и предупреждения о нежелательных зонах. "
            "Нужно для режимов отпуска.");
        grid->Add(extraTabCtrl_, 0, wxALIGN_CENTER_VERTICAL);

        grid->Add(new wxStaticText(this, wxID_ANY, "Примечание:"),
                  0, wxALIGN_TOP);
        notesField_ = new NotesField(this, wxSize(-1, 140));
        notesField_->setNote(wxString::FromUTF8(m_.notes));
        grid->Add(notesField_, 1, wxEXPAND);

        v->Add(grid, 1, wxEXPAND | wxALL, 12);
        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditModeDialog::onOk, this, wxID_OK);

        // Подсказка для нового режима: если в названии есть «отпуск»,
        // закладку точек включаем сразу — её почти всегда и открывают.
        if (isNew) {
            nameCtrl_->Bind(wxEVT_TEXT, [this](wxCommandEvent& e) {
                const wxString name = nameCtrl_->GetValue().Lower();
                if (name.Find(wxString("отпуск")) != wxNOT_FOUND)
                    extraTabCtrl_->SetValue(true);
                e.Skip();
            });
        }

        nameCtrl_->SetFocus();
        WindowState::attach(this, "dlg.edit_mode",
                            wxSize(460, 340), wxSize(440, 320));
        HelpManager::bindF1(this, "dictionaries/modes");
    }

private:
    void onOk(wxCommandEvent&) {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название не может быть пустым.", "Ошибка",
                         wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return;
        }
        m_.name       = name.utf8_string();
        m_.sort_order = sortCtrl_->GetValue();
        m_.extra_tab  = extraTabCtrl_->GetValue() ? 1 : 0;
        m_.notes      = notesField_->note().utf8_string();
        EndModal(wxID_OK);
    }

    Mode&       m_;
    wxTextCtrl* nameCtrl_;
    wxSpinCtrl* sortCtrl_;
    wxCheckBox* extraTabCtrl_;
    NotesField* notesField_ = nullptr;
};

} // namespace

// ============================================================
//  ModeDialog
// ============================================================
ModeDialog::ModeDialog(wxWindow* parent, ModeRepository& repo, bool canEdit)
    : wxDialog(parent, wxID_ANY, "Справочник режимов",
               wxDefaultPosition, wxSize(700, 500),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , canEdit_(canEdit)
{
    createControls();
    reloadList();
    WindowState::attach(this, "dlg.modes",
                        wxSize(700, 500), wxSize(520, 340));
    HelpManager::bindF1(this, "dictionaries/modes");
}

void ModeDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // Быстрый поиск по подстроке
    wxBoxSizer* searchRow = new wxBoxSizer(wxHORIZONTAL);
    searchRow->Add(new wxStaticText(this, wxID_ANY, "Поиск:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    searchCtrl_ = new wxTextCtrl(this, wxID_ANY);
    searchCtrl_->SetToolTip("Быстрый поиск по подстроке: название и примечание. "
                            "Регистр не важен.");
    searchRow->Add(searchCtrl_, 1, wxALIGN_CENTER_VERTICAL);
    v->Add(searchRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->SetToolTip("Список режимов. Двойной клик — редактирование. Сортировка по "
                      "«Названию» составная: сначала «Порядок», затем название. Порядок "
                      "можно менять перетаскиванием строк мышью (когда список упорядочен "
                      "так и поиск пуст).");
    list_->AppendColumn("Название",  wxLIST_FORMAT_LEFT, 240);
    list_->AppendColumn("Скрыт",     wxLIST_FORMAT_CENTER, 60);
    list_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Закладка",  wxLIST_FORMAT_CENTER, 90);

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

    Bind(wxEVT_BUTTON, &ModeDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &ModeDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &ModeDialog::onHide,    this, btnHide_->GetId());
    Bind(wxEVT_BUTTON, &ModeDialog::onRestore, this, btnRestore_->GetId());
    Bind(wxEVT_BUTTON, &ModeDialog::onClose,   this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &ModeDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &ModeDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &ModeDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED, &ModeDialog::onItemActivated, this, list_->GetId());
    Bind(wxEVT_TEXT,                 &ModeDialog::onSearchChanged, this, searchCtrl_->GetId());
    // События мыши не всплывают от списка к диалогу — привязываем к списку
    list_->Bind(wxEVT_LEFT_DOWN,          &ModeDialog::onLeftDown,    this);
    list_->Bind(wxEVT_MOTION,             &ModeDialog::onDragMotion,  this);
    list_->Bind(wxEVT_LEFT_UP,            &ModeDialog::onDragEnd,     this);
    list_->Bind(wxEVT_MOUSE_CAPTURE_LOST, &ModeDialog::onCaptureLost, this);

    updateButtons();

    // Оператору справочник доступен только для просмотра
    if (!canEdit_) {
        const wxString tip = "Только администратор может менять справочники.";
        btnAdd_->SetToolTip(tip);
        btnEdit_->SetToolTip(tip);
        btnHide_->SetToolTip(tip);
        btnRestore_->SetToolTip(tip);
        list_->SetToolTip("Справочник доступен только для просмотра.");
    }
}

void ModeDialog::applyFilter() {
    filtered_.clear();
    const wxString pattern = searchCtrl_->GetValue().Trim().Trim(false).Lower();

    for (const auto& m : items_) {
        if (pattern.IsEmpty()) {
            filtered_.push_back(m);
            continue;
        }
        const wxString hay = wxString::FromUTF8(m.name) + "\n" +
                             wxString::FromUTF8(m.notes);
        if (hay.Lower().Find(pattern) != wxNOT_FOUND)
            filtered_.push_back(m);
    }
}

void ModeDialog::applySort() {
    std::sort(filtered_.begin(), filtered_.end(), [this](const Mode& a, const Mode& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0:
            // «Название» — составная сортировка «Порядок + Название»
            cmp = (a.sort_order < b.sort_order) ? -1 : (a.sort_order > b.sort_order ? 1 : 0);
            if (cmp == 0) cmp = a.name.compare(b.name);
            break;
        case 1:
            cmp = (a.hidden < b.hidden) ? -1 : (a.hidden > b.hidden ? 1 : 0);
            break;
        case 2:
            cmp = a.notes.compare(b.notes);
            break;
        case 3:
            cmp = (a.extra_tab < b.extra_tab) ? -1 : (a.extra_tab > b.extra_tab ? 1 : 0);
            break;
        default:
            cmp = 0;
            break;
        }
        if (cmp == 0 && sortColumn_ != 0) cmp = a.name.compare(b.name);
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void ModeDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "Название", "Скрыт", "Примечание", "Закладка" };
    for (int i = 0; i < 4; ++i) {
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
    for (const auto& m : filtered_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(m.name));
        list_->SetItem(id, 1, m.hidden ? "да" : "");
        list_->SetItem(id, 2, wxString::FromUTF8(m.notes));
        list_->SetItem(id, 3, m.extra_tab == 1 ? "точки" : "");
        if (m.hidden) list_->SetItemTextColour(id, wxColour(150, 150, 150));
        ++row;
    }
}

void ModeDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить режимы:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applyFilter();
    applySort();
    fillList();
    updateButtons();
}

void ModeDialog::updateButtons() {
    Mode* m = selectedMode();
    btnAdd_->Enable(canEdit_);
    btnEdit_->Enable(canEdit_ && m != nullptr);
    btnHide_->Enable(canEdit_ && m != nullptr && !m->hidden);
    btnRestore_->Enable(canEdit_ && m != nullptr && m->hidden);
}

Mode* ModeDialog::selectedMode() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

int ModeDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return 0;
    return filtered_[sel].id;
}

// Выделить запись по id после перезагрузки списка и прокрутить к ней.
// Строки в list_ идут в том же порядке, что и filtered_.
void ModeDialog::selectById(int id, bool focus) {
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

void ModeDialog::onAdd(wxCommandEvent&) {
    if (!canEdit_) return;
    Mode m;
    m.sort_order = 0;
    EditModeDialog dlg(this, m, true);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(m)) {
        wxMessageBox("Не удалось добавить режим:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::ModeCreated,
        wxString::Format("ID %d '%s'", m.id, wxString::FromUTF8(m.name.c_str())));
    reloadList();
    // Выделяем только что созданный режим
    selectById(m.id, true);
}

void ModeDialog::onEdit(wxCommandEvent&) {
    Mode* m = selectedMode();
    if (!canEdit_ || !m) return;
    const int keepId = m->id;   // id при правке не меняется: по нему и вернёмся
    Mode copy = *m;
    EditModeDialog dlg(this, copy, false);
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
    EventLog::diff("Название", m->name,       copy.name,       ch);
    EventLog::diff("Порядок",  m->sort_order, copy.sort_order, ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::ModeUpdated,
            wxString::Format("ID %d '%s': %s", m->id, wxString::FromUTF8(m->name.c_str()), ch));
    reloadList();
    // Возвращаемся на ту же строку: режим мог переименоваться, id тот же
    selectById(keepId, true);
}

void ModeDialog::onHide(wxCommandEvent&) {
    Mode* m = selectedMode();
    if (!canEdit_ || !m) return;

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

    if (!repo_.hide(m->id)) {
        wxMessageBox("Не удалось скрыть запись:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::ModeHidden,
        wxString::Format("ID %d '%s'", m->id, wxString::FromUTF8(m->name.c_str())));
    reloadList();
    selectById(neighborId, true);
}

void ModeDialog::onRestore(wxCommandEvent&) {
    Mode* m = selectedMode();
    if (!canEdit_ || !m) return;
    Mode copy = *m;
    copy.hidden = false;
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось восстановить запись:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::ModeRestored,
        wxString::Format("ID %d '%s'", copy.id, wxString::FromUTF8(copy.name.c_str())));
    reloadList();
    // Восстановленная запись снова в списке - остаёмся на ней
    selectById(copy.id, true);
}

void ModeDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}

void ModeDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void ModeDialog::onColumnClick(wxListEvent& event) {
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

void ModeDialog::onItemActivated(wxListEvent&) {
    if (!canEdit_) return;
    wxCommandEvent dummy;
    onEdit(dummy);
}

void ModeDialog::onSearchChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilter();
    applySort();
    fillList();
    selectById(keepId, false);
    updateButtons();
}

// Перетаскивание строк: только когда список упорядочен по «Названию»
// (составная сортировка «Порядок + Название»), в обе стороны, и поиск пуст.
void ModeDialog::onLeftDown(wxMouseEvent& event) {
    const bool sortedByOrder = (sortColumn_ == 0);
    const bool noFilter = searchCtrl_->GetValue().Trim().Trim(false).IsEmpty();
    if (!canEdit_ || !sortedByOrder || !noFilter) {
        event.Skip();
        return;
    }

    int flags = 0;
    const long idx = list_->HitTest(event.GetPosition(), flags);
    if (idx < 0 || static_cast<size_t>(idx) >= filtered_.size()) {
        event.Skip();
        return;
    }

    mouseDown_  = true;
    pressIndex_ = static_cast<int>(idx);
    pressPoint_ = event.GetPosition();
    event.Skip();   // выделение строки делает сам список
}

void ModeDialog::onDragMotion(wxMouseEvent& event) {
    if (!dragging_) {
        if (!mouseDown_ || !event.LeftIsDown() || pressIndex_ < 0) {
            event.Skip();
            return;
        }
        const int dx = event.GetX() - pressPoint_.x;
        const int dy = event.GetY() - pressPoint_.y;
        if (dx * dx + dy * dy < 16) {
            event.Skip();
            return;
        }
        dragging_  = true;
        dragMoved_ = false;
        dragIndex_ = pressIndex_;
        list_->CaptureMouse();
    }

    if (!dragging_) {
        event.Skip();
        return;
    }

    int flags = 0;
    const long target = list_->HitTest(event.GetPosition(), flags);
    if (target >= 0 && target != dragIndex_ &&
        static_cast<size_t>(target) < filtered_.size()) {
        Mode moved = filtered_[dragIndex_];
        filtered_.erase(filtered_.begin() + dragIndex_);
        filtered_.insert(filtered_.begin() + target, moved);
        dragIndex_ = static_cast<int>(target);
        dragMoved_ = true;

        fillList();
        list_->SetItemState(dragIndex_,
                            wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                            wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
        list_->EnsureVisible(dragIndex_);
        updateButtons();
    }
}

void ModeDialog::onDragEnd(wxMouseEvent& event) {
    if (!dragging_) {
        mouseDown_  = false;
        pressIndex_ = -1;
        event.Skip();
        return;
    }
    finishDrag(true);
    mouseDown_  = false;
    pressIndex_ = -1;
}

void ModeDialog::onCaptureLost(wxMouseCaptureLostEvent&) {
    finishDrag(false);
    mouseDown_  = false;
    pressIndex_ = -1;
}

void ModeDialog::finishDrag(bool save) {
    if (!dragging_) return;
    dragging_ = false;

    if (list_->HasCapture()) list_->ReleaseMouse();

    const int keepId = (dragIndex_ >= 0 &&
                        dragIndex_ < static_cast<int>(filtered_.size()))
                       ? filtered_[dragIndex_].id : 0;

    if (save && dragMoved_) {
        std::vector<int> ids;
        ids.reserve(filtered_.size());
        for (size_t i = 0; i < filtered_.size(); ++i)
            ids.push_back(filtered_[i].id);
        // При обратной сортировке порядок номеров обратный, чтобы строка
        // осталась на месте, куда её перетащили
        if (!sortAsc_) std::reverse(ids.begin(), ids.end());

        if (!repo_.setOrder(ids)) {
            wxMessageBox("Не удалось сохранить порядок:\n" +
                             wxString::FromUTF8(repo_.lastError()),
                         "Ошибка", wxOK | wxICON_ERROR, this);
            reloadList();
            selectById(keepId, false);
            dragIndex_ = -1;
            return;
        }

        wxString name;
        for (const auto& m : filtered_)
            if (m.id == keepId) name = wxString::FromUTF8(m.name);
        EventLog::write(EventType::ModeUpdated,
            wxString::Format("ID %d '%s': изменён порядок", keepId, name));

        reloadList();
        selectById(keepId, false);
    } else if (!save) {
        reloadList();
        selectById(keepId, false);
    }

    dragIndex_ = -1;
}
