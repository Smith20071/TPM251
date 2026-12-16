#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>

#include "services/RecipeImporter.h"

// ============================================================
//  Импорт рецептов из архива/ZIP или папки (recipes.csv +
//  recipe_steps.csv). Связи не ломаются: рецепт ищется по паре
//  (материал, название), существующий обновляется на месте.
// ============================================================
class ImportRecipesDialog : public wxDialog {
public:
    ImportRecipesDialog(wxWindow* parent,
                        RecipeImporter& importer,
                        const wxString& defaultPath = wxEmptyString);

private:
    void createControls();
    void onBrowseFolder(wxCommandEvent&);
    void onBrowseArchive(wxCommandEvent&);
    void onCheck(wxCommandEvent&);
    void onImport(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    void runValidation();
    void fillTable(const RecipeImportReport& r);
    void showProblems(const RecipeImportReport& r);
    void showReport(const RecipeImportReport& r);

    RecipeImporter& importer_;
    wxString        path_;

    wxTextCtrl* pathCtrl_ = nullptr;
    wxButton*   btnFolder_ = nullptr;
    wxButton*   btnArchive_ = nullptr;
    wxListCtrl* table_ = nullptr;
    wxTextCtrl* problemsCtrl_ = nullptr;
    wxRadioBox* dupRadio_ = nullptr;
    wxCheckBox* createDicts_ = nullptr;
    wxButton*   btnCheck_ = nullptr;
    wxButton*   btnImport_ = nullptr;
    wxButton*   btnClose_ = nullptr;

    bool validated_ = false;
};
