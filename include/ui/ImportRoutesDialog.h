#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>

#include "services/RouteImporter.h"

// ============================================================
//  Импорт технологических карт из ZIP или папки (routes.csv).
//  Операции ищутся по именам: режим и рецепт (материал + название).
// ============================================================
class ImportRoutesDialog : public wxDialog {
public:
    ImportRoutesDialog(wxWindow* parent,
                       RouteImporter& importer,
                       const wxString& defaultPath = wxEmptyString);

private:
    void createControls();
    void onBrowseFolder(wxCommandEvent&);
    void onBrowseArchive(wxCommandEvent&);
    void onCheck(wxCommandEvent&);
    void onImport(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    void runValidation();
    void fillTable(const RouteImportReport& r);
    void showProblems(const RouteImportReport& r);
    void showReport(const RouteImportReport& r);

    RouteImporter& importer_;
    wxString       path_;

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
