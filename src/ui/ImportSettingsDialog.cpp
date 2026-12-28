#include "ui/ImportSettingsDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/statbox.h>

#include "services/EventLog.h"
#include "utils/Logger.h"

ImportSettingsDialog::ImportSettingsDialog(wxWindow* parent,
                                           SettingsImporter& importer,
                                           const wxString& defaultPath)
    : wxDialog(parent, wxID_ANY, "Импорт настроек",
               wxDefaultPosition, wxSize(900, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , importer_(importer)
    , path_(defaultPath)
{
    if (!path_.IsEmpty() && !wxFileName::DirExists(path_) &&
        !wxFileName::FileExists(path_)) {
        path_.clear();
    }

    createControls();

    if (!path_.IsEmpty())
        runValidation();

    WindowState::attach(this, "dlg.import_settings",
                        wxSize(900, 600), wxSize(720, 480));
    HelpManager::bindF1(this, "exchange");
}

void ImportSettingsDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxBoxSizer* pathRow = new wxBoxSizer(wxHORIZONTAL);
    pathRow->Add(new wxStaticText(this, wxID_ANY, "Архив или папка:"),
                 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    pathCtrl_ = new wxTextCtrl(this, wxID_ANY, path_,
                               wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    pathCtrl_->SetToolTip("ZIP-архив или папка с settings.csv. Файл создаётся "
                          "экспортом настроек (меню Файл).");
    pathRow->Add(pathCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnFolder_ = new wxButton(this, wxID_ANY, "Папка...");
    pathRow->Add(btnFolder_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnArchive_ = new wxButton(this, wxID_ANY, "Архив...");
    btnArchive_->SetToolTip("Выбрать ZIP-архив с настройками.");
    pathRow->Add(btnArchive_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(pathRow, 0, wxEXPAND | wxALL, 8);

    v->Add(new wxStaticText(this, wxID_ANY, "Сводка по разделам:"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);

    table_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 110),
                            wxLC_REPORT | wxLC_SINGLE_SEL);
    table_->AppendColumn("Раздел",    wxLIST_FORMAT_LEFT, 200);
    table_->AppendColumn("Строк",     wxLIST_FORMAT_RIGHT, 90);
    table_->AppendColumn("Новых",     wxLIST_FORMAT_RIGHT, 90);
    table_->AppendColumn("Обновлено", wxLIST_FORMAT_RIGHT, 90);
    table_->AppendColumn("Пропущено", wxLIST_FORMAT_RIGHT, 100);
    v->Add(table_, 0, wxEXPAND | wxLEFT | wxRIGHT, 8);

    wxStaticBoxSizer* box = new wxStaticBoxSizer(wxVERTICAL, this, "Проблемы и пропуски");
    problemsCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
    box->Add(problemsCtrl_, 1, wxEXPAND | wxALL, 6);
    v->Add(box, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);
    bottom->AddStretchSpacer();

    btnCheck_  = new wxButton(this, wxID_ANY, "Проверить");
    btnImport_ = new wxButton(this, wxID_ANY, "Импортировать");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnCheck_->SetToolTip("Прочитать файл и проверить, ничего не записывая в базу.");
    btnImport_->SetToolTip("Применить настройки одной транзакцией. После импорта "
                           "каналы связи и плитки перезапускаются.");

    bottom->Add(btnCheck_,  0, wxRIGHT, 6);
    bottom->Add(btnImport_, 0, wxRIGHT, 6);
    bottom->Add(btnClose_,  0);

    v->Add(bottom, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ImportSettingsDialog::onBrowseFolder, this, btnFolder_->GetId());
    Bind(wxEVT_BUTTON, &ImportSettingsDialog::onBrowseArchive, this, btnArchive_->GetId());
    Bind(wxEVT_BUTTON, &ImportSettingsDialog::onCheck, this, btnCheck_->GetId());
    Bind(wxEVT_BUTTON, &ImportSettingsDialog::onImport, this, btnImport_->GetId());
    Bind(wxEVT_BUTTON, &ImportSettingsDialog::onClose, this, wxID_CANCEL);

    btnImport_->Enable(false);
    btnCheck_->Enable(!path_.IsEmpty());
}

void ImportSettingsDialog::onBrowseFolder(wxCommandEvent&) {
    wxDirDialog dlg(this, "Выберите папку с настройками", path_,
                    wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    path_ = dlg.GetPath();
    pathCtrl_->SetValue(path_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportSettingsDialog::onBrowseArchive(wxCommandEvent&) {
    wxFileDialog dlg(this, "Выберите архив с настройками", wxEmptyString, wxEmptyString,
                     "Архив настроек (*.zip)|*.zip|Все файлы (*.*)|*.*",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    path_ = dlg.GetPath();
    pathCtrl_->SetValue(path_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportSettingsDialog::onCheck(wxCommandEvent&) {
    runValidation();
}

void ImportSettingsDialog::runValidation() {
    validated_ = false;
    btnImport_->Enable(false);
    if (path_.IsEmpty()) return;

    SettingsImportReport report;
    if (!importer_.validate(path_.utf8_string(), report)) {
        table_->DeleteAllItems();
        problemsCtrl_->SetValue(
            "Не удалось прочитать архив:\n" + wxString::FromUTF8(importer_.lastError()));
        return;
    }

    fillTable(report);
    showProblems(report);
    validated_ = true;
    btnImport_->Enable(true);
}

void ImportSettingsDialog::fillTable(const SettingsImportReport& r) {
    table_->DeleteAllItems();

    struct Row { const char* title; const SettingsImportStat& stat; };
    const Row rows[] = {
        { "Общие параметры", r.general },
        { "Интерфейсы связи", r.connections },
        { "Печи", r.devices },
    };

    long i = 0;
    for (const auto& row : rows) {
        long id = table_->InsertItem(i, wxString(row.title));
        table_->SetItem(id, 1, wxString::Format("%d", row.stat.rows));
        table_->SetItem(id, 2, wxString::Format("%d", row.stat.created));
        table_->SetItem(id, 3, wxString::Format("%d", row.stat.updated));
        table_->SetItem(id, 4, wxString::Format("%d", row.stat.skipped));
        if (row.stat.skipped > 0)
            table_->SetItemTextColour(id, wxColour(180, 60, 0));
        ++i;
    }
}

void ImportSettingsDialog::showProblems(const SettingsImportReport& r) {
    if (r.problems.empty()) {
        problemsCtrl_->SetValue("Проблем не найдено. Настройки можно импортировать.");
        return;
    }

    wxString text = wxString::Format("Найдено проблем: %d\n\n",
                                     static_cast<int>(r.problems.size()));
    for (const auto& p : r.problems)
        text += "• " + p + "\n";
    problemsCtrl_->SetValue(text);
}

void ImportSettingsDialog::onImport(wxCommandEvent&) {
    if (path_.IsEmpty()) return;

    const int answer = wxMessageBox(
        wxString::Format(
            "Применить настройки из:\n%s\n\n"
            "Будут перезаписаны общие параметры, интерфейсы связи и печи. "
            "Пользователи не изменяются. После импорта каналы связи и плитки "
            "перезапустятся.",
            path_),
        "Импорт настроек", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (answer != wxYES) return;

    SettingsImportReport report;
    if (!importer_.run(path_.utf8_string(), report)) {
        wxMessageBox("Импорт не выполнен:\n" + wxString::FromUTF8(importer_.lastError()),
                     "Импорт настроек", wxOK | wxICON_ERROR, this);
        return;
    }

    fillTable(report);
    showReport(report);

    EventLog::write(EventType::ImportSettings,
        wxString::Format("Настройки: общих %d, интерфейсов %d (новых %d), устройств %d",
                         report.general.rows, report.connections.rows,
                         report.connections.created, report.devices.rows));

    // Закрываемся с OK — MainFrame перезапустит каналы и обновит плитки
    EndModal(wxID_OK);
}

void ImportSettingsDialog::showReport(const SettingsImportReport& r) {
    wxString msg = wxString::Format(
        "Импорт завершён.\n\n"
        "Общих параметров:  %d (пропущено %d)\n"
        "Интерфейсов связи: %d новых, %d обновлено, %d пропущено\n"
        "Печей:             %d новых, %d обновлено, %d пропущено\n",
        r.general.rows, r.general.skipped,
        r.connections.created, r.connections.updated, r.connections.skipped,
        r.devices.created, r.devices.updated, r.devices.skipped);

    if (!r.problems.empty())
        msg += wxString::Format("\nПроблем: %d. Подробности — под сводкой.",
                                static_cast<int>(r.problems.size()));

    wxMessageBox(msg, "Импорт настроек", wxOK | wxICON_INFORMATION, this);

    Logger::info(wxString::Format(
        "Импорт настроек: общих %d, интерфейсов %d/%d/%d, печей %d/%d/%d",
        r.general.rows, r.connections.created, r.connections.updated,
        r.connections.skipped, r.devices.created, r.devices.updated,
        r.devices.skipped).ToStdString());
}

void ImportSettingsDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}
