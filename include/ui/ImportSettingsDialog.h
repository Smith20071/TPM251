#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>

#include "services/SettingsImporter.h"

// ============================================================
//  Импорт настроек из ZIP/папки (settings.csv): общие параметры,
//  интерфейсы связи, печи. Пользователи не импортируются.
// ============================================================
class ImportSettingsDialog : public wxDialog {
public:
    ImportSettingsDialog(wxWindow* parent,
                         SettingsImporter& importer,
                         const wxString& defaultPath = wxEmptyString);

private:
    void createControls();
    void onBrowseFolder(wxCommandEvent&);
    void onBrowseArchive(wxCommandEvent&);
    void onCheck(wxCommandEvent&);
    void onImport(wxCommandEvent&);
    void onClose(wxCommandEvent&);

    void runValidation();
    void fillTable(const SettingsImportReport& r);
    void showProblems(const SettingsImportReport& r);
    void showReport(const SettingsImportReport& r);

    SettingsImporter& importer_;
    wxString          path_;

    wxTextCtrl* pathCtrl_ = nullptr;
    wxButton*   btnFolder_ = nullptr;
    wxButton*   btnArchive_ = nullptr;
    wxListCtrl* table_ = nullptr;
    wxTextCtrl* problemsCtrl_ = nullptr;
    wxButton*   btnCheck_ = nullptr;
    wxButton*   btnImport_ = nullptr;
    wxButton*   btnClose_ = nullptr;

    bool validated_ = false;
};
