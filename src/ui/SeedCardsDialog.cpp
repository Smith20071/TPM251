#include "ui/SeedCardsDialog.h"
#include "utils/HelpManager.h"

SeedCardsDialog::SeedCardsDialog(wxWindow* parent,
                                 const seeddata::TemplateTextStats& stats)
    : wxDialog(parent, wxID_ANY, "Обновление шаблонов тех. карт",
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxStaticText* info = new wxStaticText(this, wxID_ANY, wxString::Format(
        "В data/seed пришёл обновлённый комплект шаблонов технологических карт.\n"
        "Найдено шаблонов: %d.\n"
        "Отличается от базы: «Примечание» — у %d, «Назначение» — у %d.\n\n"
        "Отметьте поля, которые нужно заменить в существующих шаблонах:",
        stats.matched, stats.differentNotes, stats.differentPurpose));
    v->Add(info, 0, wxALL, 16);

    notesCheck_ = new wxCheckBox(this, wxID_ANY,
                                 "Обновить поле «Примечание»");
    if (stats.differentNotes == 0) {
        notesCheck_->SetLabel("«Примечание» — уже совпадает");
        notesCheck_->Enable(false);
    }
    v->Add(notesCheck_, 0, wxLEFT | wxRIGHT | wxTOP, 16);

    purposeCheck_ = new wxCheckBox(this, wxID_ANY,
                                   "Обновить поле «Назначение»");
    if (stats.differentPurpose == 0) {
        purposeCheck_->SetLabel("«Назначение» — уже совпадает");
        purposeCheck_->Enable(false);
    }
    v->Add(purposeCheck_, 0, wxLEFT | wxRIGHT | wxTOP, 12);

    wxStaticText* warning = new wxStaticText(this, wxID_ANY,
        "Внимание: старые значения выбранных полей будут заменены.\n"
        "Остальные поля шаблонов, рецепты, тех. карты и настройки\n"
        "не изменяются. Шаблоны ищутся по паре «материал + название».");
    warning->SetForegroundColour(wxColour(170, 30, 30));
    v->Add(warning, 0, wxALL, 16);

    wxBoxSizer* buttons = new wxBoxSizer(wxHORIZONTAL);
    okButton_ = new wxButton(this, wxID_OK, "Обновить выбранное");
    wxButton* later = new wxButton(this, wxID_CANCEL, "Не сейчас");
    buttons->AddStretchSpacer();
    buttons->Add(okButton_, 0, wxRIGHT, 8);
    buttons->Add(later, 0);
    v->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    SetSizerAndFit(v);
    CentreOnParent();

    Bind(wxEVT_CHECKBOX, &SeedCardsDialog::onCheckChanged, this);
    updateOkButton();
    HelpManager::bindF1(this, "updates");
}

bool SeedCardsDialog::UpdateNotes() const {
    return notesCheck_ && notesCheck_->IsEnabled() && notesCheck_->IsChecked();
}

bool SeedCardsDialog::UpdatePurpose() const {
    return purposeCheck_ && purposeCheck_->IsEnabled() && purposeCheck_->IsChecked();
}

void SeedCardsDialog::updateOkButton() {
    okButton_->Enable(UpdateNotes() || UpdatePurpose());
}

void SeedCardsDialog::onCheckChanged(wxCommandEvent&) {
    updateOkButton();
}
