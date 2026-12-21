#include "ui/SelectDefaultDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

SelectDefaultDialog::SelectDefaultDialog(wxWindow* parent,
                                         DefaultRepository&  repo,
                                         const std::vector<Material>& materials,
                                         const std::vector<Mode>&     modes,
                                         int initialMaterialId,
                                         int initialModeId)
    : wxDialog(parent, wxID_ANY, "Выбор шаблона из справочника",
               wxDefaultPosition, wxSize(700, 500),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materials_(materials)
    , modes_(modes)
    , initialMaterialId_(initialMaterialId)
    , initialModeId_(initialModeId)
{
    createControls();
    WindowState::attach(this, "dlg.select_default",
                        wxSize(700, 500), wxSize(560, 380));
    HelpManager::bindF1(this, "dictionaries/defaults");
}

void SelectDefaultDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxFlexGridSizer* top = new wxFlexGridSizer(2, 2, 8, 8);
    top->AddGrowableCol(1, 1);

    top->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
             0, wxALIGN_CENTER_VERTICAL);
    materialChoice_ = new wxChoice(this, wxID_ANY);
    for (const auto& m : materials_)
        materialChoice_->Append(wxString::FromUTF8(m.name));

    for (size_t i = 0; i < materials_.size(); ++i) {
        if (materials_[i].id == initialMaterialId_) {
            materialChoice_->SetSelection(static_cast<int>(i));
            break;
        }
    }
    top->Add(materialChoice_, 1, wxEXPAND);

    top->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
             0, wxALIGN_CENTER_VERTICAL);
    modeChoice_ = new wxChoice(this, wxID_ANY);
    for (const auto& m : modes_)
        modeChoice_->Append(wxString::FromUTF8(m.name));

    for (size_t i = 0; i < modes_.size(); ++i) {
        if (modes_[i].id == initialModeId_) {
            modeChoice_->SetSelection(static_cast<int>(i));
            break;
        }
    }
    top->Add(modeChoice_, 1, wxEXPAND);

    v->Add(top, 0, wxEXPAND | wxALL, 12);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Имя шаблона", wxLIST_FORMAT_LEFT, 320);
    list_->AppendColumn("Среда",       wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Шагов",       wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Темп. 1-го шага", wxLIST_FORMAT_RIGHT, 120);

    v->Add(list_, 1, wxEXPAND | wxALL, 12);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnOk_     = new wxButton(this, wxID_OK, "Выбрать");
    btnCancel_ = new wxButton(this, wxID_CANCEL, "Отмена");
    h->AddStretchSpacer();
    h->Add(btnOk_,     0, wxRIGHT, 6);
    h->Add(btnCancel_, 0);

    v->Add(h, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
    SetSizer(v);

    Bind(wxEVT_CHOICE, &SelectDefaultDialog::onMaterialChanged, this, materialChoice_->GetId());
    Bind(wxEVT_CHOICE, &SelectDefaultDialog::onModeChanged,     this, modeChoice_->GetId());
    Bind(wxEVT_BUTTON, &SelectDefaultDialog::onOk,              this, wxID_OK);
    Bind(wxEVT_BUTTON, &SelectDefaultDialog::onCancel,          this, wxID_CANCEL);
    Bind(wxEVT_LIST_ITEM_SELECTED,   &SelectDefaultDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &SelectDefaultDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &SelectDefaultDialog::onItemActivated,    this, list_->GetId());

    reloadList();
    updateButtons();
}

void SelectDefaultDialog::reloadList() {
    items_.clear();
    list_->DeleteAllItems();

    int matSel = materialChoice_->GetSelection();
    int modeSel = modeChoice_->GetSelection();
    if (matSel == wxNOT_FOUND || modeSel == wxNOT_FOUND) {
        updateButtons();
        return;
    }

    int materialId = materials_[matSel].id;
    int modeId     = modes_[modeSel].id;

    if (!repo_.listByMaterialAndMode(materialId, modeId, items_)) {
        wxMessageBox("Не удалось загрузить шаблоны:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        updateButtons();
        return;
    }

    long row = 0;
    for (const auto& d : items_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(d.name));
        list_->SetItem(id, 1, wxString::FromUTF8(d.cooling_name));
        list_->SetItem(id, 2, wxString::Format("%d", static_cast<int>(d.steps.size())));

        wxString firstTemp = "—";
        if (!d.steps.empty())
            firstTemp = wxString::Format("%d °C", d.steps[0].temp);
        list_->SetItem(id, 3, firstTemp);

        ++row;
    }
    updateButtons();
}

void SelectDefaultDialog::updateButtons() {
    btnOk_->Enable(selectedItem() != nullptr);
}

Default* SelectDefaultDialog::selectedItem() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= items_.size()) return nullptr;
    return &items_[sel];
}

void SelectDefaultDialog::onMaterialChanged(wxCommandEvent&) {
    reloadList();
}

void SelectDefaultDialog::onModeChanged(wxCommandEvent&) {
    reloadList();
}

void SelectDefaultDialog::onOk(wxCommandEvent&) {
    Default* d = selectedItem();
    if (!d) {
        wxMessageBox("Выберите шаблон из списка.",
                     "Выбор шаблона", wxOK | wxICON_WARNING, this);
        return;
    }
    selectedDefault_ = *d;
    EndModal(wxID_OK);
}

void SelectDefaultDialog::onCancel(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}

void SelectDefaultDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void SelectDefaultDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    onOk(dummy);
}
