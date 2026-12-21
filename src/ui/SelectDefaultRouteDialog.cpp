#include "ui/SelectDefaultRouteDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <algorithm>
#include <cmath>

namespace {

// Ошибка: 0, если target внутри диапазона; иначе расстояние до ближайшей границы
int hardnessError(const DefaultRoute& r, int target) {
    if (target < r.hard_min) return r.hard_min - target;
    if (target > r.hard_max) return target - r.hard_max;
    return 0;
}

} // namespace

SelectDefaultRouteDialog::SelectDefaultRouteDialog(wxWindow* parent,
                                                   DefaultRouteRepository& repo,
                                                   int materialId,
                                                   int targetHardness)
    : wxDialog(parent, wxID_ANY,
               wxString::Format("Рекомендованные карты (цель: %d HRC)", targetHardness),
               wxDefaultPosition, wxSize(1000, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materialId_(materialId)
    , targetHardness_(targetHardness)
{
    createControls();

    // По умолчанию список упорядочен по отклонению от целевой твёрдости:
    // первыми идут карты, в диапазон которых цель попадает.
    sortColumn_ = 1;
    sortAsc_    = true;

    reloadList();
    WindowState::attach(this, "dlg.select_default_route",
                        wxSize(1000, 600), wxSize(700, 420));
    HelpManager::bindF1(this, "default_routes");

    if (items_.empty()) {
        wxMessageBox(
            "Для выбранной марки стали шаблонов тех. карт нет.\n\n"
            "Шаблоны тех. карт пока не загружены. "
            "Операции можно добавить вручную кнопкой «Добавить» "
            "и выбрать для них рецепты.",
            "Подбор из справочника", wxOK | wxICON_INFORMATION, this);
    }
}

void SelectDefaultRouteDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Название",   wxLIST_FORMAT_LEFT, 240);
    list_->AppendColumn("Отклонение",  wxLIST_FORMAT_CENTER, 90);
    list_->AppendColumn("Твёрдость",  wxLIST_FORMAT_CENTER, 80);
    list_->AppendColumn("Шаг 1",      wxLIST_FORMAT_LEFT, 160);
    list_->AppendColumn("Шаг 2",      wxLIST_FORMAT_LEFT, 160);
    list_->AppendColumn("Шаг 3",      wxLIST_FORMAT_LEFT, 160);
    list_->AppendColumn("Назначение", wxLIST_FORMAT_LEFT, 200);

    v->Add(list_, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnOk_     = new wxButton(this, wxID_OK, "Выбрать");
    btnCancel_ = new wxButton(this, wxID_CANCEL, "Отмена");
    h->AddStretchSpacer();
    h->Add(btnOk_,     0, wxRIGHT, 6);
    h->Add(btnCancel_, 0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(v);

    Bind(wxEVT_LIST_COL_CLICK,       &SelectDefaultRouteDialog::onColumnClick,      this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_SELECTED,   &SelectDefaultRouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &SelectDefaultRouteDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &SelectDefaultRouteDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_BUTTON,               &SelectDefaultRouteDialog::onOk,              this, wxID_OK);
    Bind(wxEVT_BUTTON,               &SelectDefaultRouteDialog::onCancel,          this, wxID_CANCEL);

    updateButtons();
}

void SelectDefaultRouteDialog::reloadList() {
    if (!repo_.listByMaterial(materialId_, items_)) {
        wxMessageBox("Не удалось загрузить карты:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        items_.clear();
    }
    applySort();
    fillList();
    updateButtons();
}

void SelectDefaultRouteDialog::applySort() {
    std::sort(items_.begin(), items_.end(), [this](const DefaultRoute& a, const DefaultRoute& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.name.compare(b.name); break;
        case 1:
            // Сортировка по отклонению: ближайший к target — первый
            cmp = hardnessError(a, targetHardness_) - hardnessError(b, targetHardness_);
            if (cmp == 0) {
                // При равном отклонении выше карта с более узким диапазоном
                const int wa = a.hard_max - a.hard_min;
                const int wb = b.hard_max - b.hard_min;
                cmp = (wa < wb) ? -1 : (wa > wb ? 1 : a.name.compare(b.name));
            }
            break;
        case 2:
            cmp = (a.hard_min < b.hard_min) ? -1 : (a.hard_min > b.hard_min ? 1 : 0);
            break;
        case 3: cmp = a.op1_name.compare(b.op1_name); break;
        case 4: cmp = a.op2_name.compare(b.op2_name); break;
        case 5: cmp = a.op3_name.compare(b.op3_name); break;
        case 6: cmp = a.purpose.compare(b.purpose); break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void SelectDefaultRouteDialog::fillList() {
    list_->DeleteAllItems();

    long row = 0;
    for (const auto& r : items_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(r.name));

        // Отклонение от целевой твёрдости
        const int err = hardnessError(r, targetHardness_);
        if (err == 0)      list_->SetItem(id, 1, "в диапазоне");
        else if (r.hard_max < targetHardness_)
            list_->SetItem(id, 1, wxString::Format("-%d", err));
        else
            list_->SetItem(id, 1, wxString::Format("+%d", err));

        list_->SetItem(id, 2, wxString::Format("%d-%d", r.hard_min, r.hard_max));
        list_->SetItem(id, 3, wxString::FromUTF8(r.op1_name));
        list_->SetItem(id, 4, wxString::FromUTF8(r.op2_name));
        list_->SetItem(id, 5, wxString::FromUTF8(r.op3_name));
        list_->SetItem(id, 6, wxString::FromUTF8(r.purpose));

        // Подсветка зелёным — если target внутри диапазона
        if (targetHardness_ >= r.hard_min && targetHardness_ <= r.hard_max) {
            list_->SetItemBackgroundColour(id, wxColour(220, 255, 220));
        }

        ++row;
    }
}

void SelectDefaultRouteDialog::updateButtons() {
    btnOk_->Enable(selectedRoutePtr() != nullptr);
}

DefaultRoute* SelectDefaultRouteDialog::selectedRoutePtr() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

void SelectDefaultRouteDialog::onColumnClick(wxListEvent& event) {
    int col = event.GetColumn();
    if (col == sortColumn_) sortAsc_ = !sortAsc_;
    else { sortColumn_ = col; sortAsc_ = true; }

    applySort();
    fillList();
    updateButtons();
}

void SelectDefaultRouteDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void SelectDefaultRouteDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onOk(dummy);
}

void SelectDefaultRouteDialog::onOk(wxCommandEvent&) {
    DefaultRoute* r = selectedRoutePtr();
    if (!r) {
        wxMessageBox("Выберите карту.", "Выбор карты",
                     wxOK | wxICON_WARNING, this);
        return;
    }
    selectedRoute_ = *r;
    EndModal(wxID_OK);
}

void SelectDefaultRouteDialog::onCancel(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}
