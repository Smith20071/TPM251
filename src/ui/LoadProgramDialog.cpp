#include "ui/LoadProgramDialog.h"
#include "ui/PartDialog.h"
#include "services/EventLog.h"
#include <algorithm>

LoadProgramDialog::LoadProgramDialog(wxWindow* parent,
                                     PartRepository&     repo,
                                     MaterialRepository& materials,
                                     ModeRepository&     modes,
                                     CoolingRepository&  cooling,
                                     DefaultRepository&  defaults,
                                     int deviceId,
                                     int currentProgram,
                                     int lastPartId)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("Загрузка программы в печь %d", deviceId),
               wxDefaultPosition, wxSize(880, 540),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materials_(materials)
    , modes_(modes)
    , cooling_(cooling)
    , defaults_(defaults)
    , deviceId_(deviceId)
    , currentProgram_(currentProgram)
    , lastPartId_(lastPartId)
{
    createControls();
    reloadList();

    // Первоначальное выделение: последний рецепт для этой печи
    if (lastPartId_ > 0) {
        selectPartById(lastPartId_);
    }

    CentreOnParent();
}

// ============================================================
//  Создание контролов
// ============================================================
void LoadProgramDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Название", wxLIST_FORMAT_LEFT, 280);
    list_->AppendColumn("Материал", wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Режим",    wxLIST_FORMAT_LEFT, 130);
    list_->AppendColumn("Среда",    wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Шагов",    wxLIST_FORMAT_RIGHT, 60);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);

    h->Add(new wxStaticText(this, wxID_ANY, "Программа ТРМ251:"),
           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);

    slotChoice_ = new wxChoice(this, wxID_ANY);
    slotChoice_->Append("1");
    slotChoice_->Append("2");
    slotChoice_->Append("3");

    int initialSlot = (currentProgram_ >= 1 && currentProgram_ <= 3)
                      ? currentProgram_ : 1;
    slotChoice_->SetSelection(initialSlot - 1);
    h->Add(slotChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);

    h->AddStretchSpacer();

    btnOk_        = new wxButton(this, wxID_OK, "Загрузить");
    btnOpenParts_ = new wxButton(this, wxID_ANY, "Открыть рецепты...");
    btnCancel_    = new wxButton(this, wxID_CANCEL, "Отмена");

    h->Add(btnOk_,        0, wxRIGHT, 6);
    h->Add(btnOpenParts_, 0, wxRIGHT, 6);
    h->Add(btnCancel_,    0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &LoadProgramDialog::onOk,         this, wxID_OK);
    Bind(wxEVT_BUTTON, &LoadProgramDialog::onCancel,     this, wxID_CANCEL);
    Bind(wxEVT_BUTTON, &LoadProgramDialog::onOpenParts,  this, btnOpenParts_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &LoadProgramDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &LoadProgramDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_SELECTED,   &LoadProgramDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &LoadProgramDialog::onSelectionChanged, this, list_->GetId());

    updateButtons();
}

// ============================================================
//  Загрузка / сортировка / заполнение
// ============================================================
void LoadProgramDialog::reloadList() {
    if (!repo_.listAll(items_)) {
        wxMessageBox("Не удалось загрузить рецепты:\n"
                     + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applySort();
    fillList();
    updateButtons();
}

void LoadProgramDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const Part& a, const Part& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.name.compare(b.name); break;
        case 1: cmp = a.material_name.compare(b.material_name); break;
        case 2: cmp = a.mode_name.compare(b.mode_name); break;
        case 3: cmp = a.cooling_name.compare(b.cooling_name); break;
        case 4:
            cmp = (a.steps.size() < b.steps.size()) ? -1
                : (a.steps.size() > b.steps.size() ? 1 : 0);
            break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void LoadProgramDialog::fillList() {
    list_->DeleteAllItems();

    wxString cols[] = { "Название", "Материал", "Режим", "Среда", "Шагов" };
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
    for (const auto& p : items_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(p.name));
        list_->SetItem(id, 1, wxString::FromUTF8(p.material_name));
        list_->SetItem(id, 2, wxString::FromUTF8(p.mode_name));
        list_->SetItem(id, 3, wxString::FromUTF8(p.cooling_name));
        list_->SetItem(id, 4, wxString::Format("%d",
                              static_cast<int>(p.steps.size())));
        ++row;
    }
}

// ============================================================
//  Выделение
// ============================================================
void LoadProgramDialog::selectPartById(int partId) {
    if (partId <= 0 || items_.empty()) return;

    // Снять текущее выделение
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel >= 0)
        list_->SetItemState(sel, 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);

    // Найти и выделить
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id == partId) {
            list_->SetItemState(static_cast<long>(i),
                                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
            list_->EnsureVisible(static_cast<long>(i));
            break;
        }
    }
    updateButtons();
}

void LoadProgramDialog::selectLastModified() {
    if (items_.empty()) return;

    size_t bestIdx = 0;
    for (size_t i = 1; i < items_.size(); ++i) {
        if (items_[i].updated_at > items_[bestIdx].updated_at) {
            bestIdx = i;
        }
    }

    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel >= 0)
        list_->SetItemState(sel, 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);

    list_->SetItemState(static_cast<long>(bestIdx),
                        wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                        wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
    list_->EnsureVisible(static_cast<long>(bestIdx));

    updateButtons();
}

// ============================================================
//  Кнопки
// ============================================================
void LoadProgramDialog::updateButtons() {
    btnOk_->Enable(selectedPartPtr() != nullptr);
}

Part* LoadProgramDialog::selectedPartPtr() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

// ============================================================
//  Обработчики
// ============================================================
void LoadProgramDialog::onOk(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) {
        wxMessageBox("Выберите рецепт из списка.",
                     "Загрузка программы", wxOK | wxICON_WARNING, this);
        return;
    }

    if (p->steps.empty()) {
        wxMessageBox("У выбранного рецепта нет шагов. Загрузка невозможна.",
                     "Загрузка программы", wxOK | wxICON_WARNING, this);
        return;
    }

    if (p->steps.size() > 5) {
        wxMessageBox("В рецепте больше 5 шагов — прибор столько не примет.",
                     "Загрузка программы", wxOK | wxICON_WARNING, this);
        return;
    }

    selectedPart_ = *p;
    selectedSlot_ = slotChoice_->GetSelection() + 1;
    EndModal(wxID_OK);
}

void LoadProgramDialog::onCancel(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void LoadProgramDialog::onOpenParts(wxCommandEvent&) {
    PartDialog dlg(this, repo_, materials_, modes_, cooling_, defaults_);
    dlg.ShowModal();

    reloadList();
    // После редактирования рецептов — выделяем последний изменённый,
    // а не lastPartId_ (он мог устареть)
    selectLastModified();
}

void LoadProgramDialog::onColumnClick(wxListEvent& event) {
    int col = event.GetColumn();
    if (col == sortColumn_) {
        sortAsc_ = !sortAsc_;
    } else {
        sortColumn_ = col;
        sortAsc_ = true;
    }
    applySort();
    fillList();
    // Перевыделить тот же рецепт, что был выделен до сортировки
    // (по id, потому что индексы изменились)
    // Но проще — снять выделение, пользователь сам выберет.
    // Для UX оставим выделение по lastPartId_ или по первому
    if (lastPartId_ > 0) selectPartById(lastPartId_);
    updateButtons();
}

void LoadProgramDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onOk(dummy);
}

void LoadProgramDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}