#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>

#include "services/ReferenceImporter.h"

class ImportReferencesDialog : public wxDialog {
public:
    ImportReferencesDialog(wxWindow* parent,
                           ReferenceImporter& importer,
                           const wxString& defaultFolder);

private:
    void createControls();
    void onBrowse(wxCommandEvent&);
    void onArchive(wxCommandEvent&);
    void onCheck(wxCommandEvent&);
    void onImport(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    void runValidation();
    void fillTable(const RefImportReport& report);
    void showProblems(const RefImportReport& report);
    void showReport(const RefImportReport& report);

    ReferenceImporter& importer_;
    wxString folder_;

    wxTextCtrl*   pathCtrl_;
    wxButton*     btnBrowse_;
    wxButton*     btnArchive_;
    wxListCtrl*   table_;
    wxTextCtrl*   problemsCtrl_;
    wxRadioBox*   dupRadio_;
    wxButton*     btnCheck_;
    wxButton*     btnImport_;
    wxButton*     btnClose_;

    bool validated_ = false;
};
