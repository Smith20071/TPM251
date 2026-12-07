#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "services/CsvImporter.h"

class ImportDefaultsDialog : public wxDialog {
public:
    ImportDefaultsDialog(wxWindow* parent,
                         CsvImporter& importer,
                         const wxString& defaultPath);

private:
    void createControls();
    void onBrowse(wxCommandEvent&);
    void onImport(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    void loadPreview();
    void clearPreview();
    void showReport(const ImportReport& report);

    CsvImporter& importer_;
    wxString     currentPath_;
    wxString     defaultPath_;

    wxTextCtrl*   pathCtrl_;
    wxButton*     btnBrowse_;
    wxListCtrl*   previewList_;
    wxStaticText* summaryText_;
    wxButton*     btnImport_;
    wxButton*     btnClose_;
};