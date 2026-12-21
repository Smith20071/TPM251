#include "ui/ImportRoutesDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/statbox.h>

#include "services/EventLog.h"
#include "utils/Logger.h"

ImportRoutesDialog::ImportRoutesDialog(wxWindow* parent,
                                       RouteImporter& importer,
                                       const wxString& defaultPath)
    : wxDialog(parent, wxID_ANY, "Импорт технологических карт",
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

    WindowState::attach(this, "dlg.import_routes",
                        wxSize(900, 600), wxSize(720, 480));
    HelpManager::bindF1(this, "exchange");
}

void ImportRoutesDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxBoxSizer* pathRow = new wxBoxSizer(wxHORIZONTAL);
    pathRow->Add(new wxStaticText(this, wxID_ANY, "Архив или папка:"),
                 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    pathCtrl_ = new wxTextCtrl(this, wxID_ANY, path_,
                               wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    pathCtrl_->SetToolTip("ZIP-архив или папка с routes.csv. Файл создаётся экспортом "
                          "из окна карт (меню Файл). Рецепты, на которые ссылаются "
                          "карты, должны уже быть в базе.");
    pathRow->Add(pathCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnFolder_ = new wxButton(this, wxID_ANY, "Папка...");
    pathRow->Add(btnFolder_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnArchive_ = new wxButton(this, wxID_ANY, "Архив...");
    btnArchive_->SetToolTip("Выбрать ZIP-архив с картами.");
    pathRow->Add(btnArchive_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(pathRow, 0, wxEXPAND | wxALL, 8);

    v->Add(new wxStaticText(this, wxID_ANY, "Сводка по таблицам:"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);

    table_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 90),
                            wxLC_REPORT | wxLC_SINGLE_SEL);
    table_->AppendColumn("Таблица",   wxLIST_FORMAT_LEFT, 200);
    table_->AppendColumn("Файл",      wxLIST_FORMAT_LEFT, 200);
    table_->AppendColumn("Строк",     wxLIST_FORMAT_RIGHT, 80);
    table_->AppendColumn("Пропущено", wxLIST_FORMAT_RIGHT, 100);
    v->Add(table_, 0, wxEXPAND | wxLEFT | wxRIGHT, 8);

    wxStaticBoxSizer* box = new wxStaticBoxSizer(wxVERTICAL, this, "Проблемы и пропуски");
    problemsCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
    box->Add(problemsCtrl_, 1, wxEXPAND | wxALL, 6);
    v->Add(box, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);

    const wxString dupChoices[] = { "Перезаписать существующие", "Пропустить существующие" };
    dupRadio_ = new wxRadioBox(this, wxID_ANY, "Если карта уже есть в базе",
                               wxDefaultPosition, wxDefaultSize,
                               2, dupChoices, 1, wxRA_SPECIFY_COLS);
    dupRadio_->SetToolTip("Карта ищется по паре «материал + название» и обновляется "
                          "на месте — её id не меняется.");
    bottom->Add(dupRadio_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    createDicts_ = new wxCheckBox(this, wxID_ANY,
        "Создавать недостающие справочники");
    createDicts_->SetValue(true);
    createDicts_->SetToolTip("Если в базе нет материала или режима из карты — создать "
                             "их с тем же названием. Рецепты не создаются: их нужно "
                             "импортировать заранее.");
    bottom->Add(createDicts_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    bottom->AddStretchSpacer();

    btnCheck_  = new wxButton(this, wxID_ANY, "Проверить");
    btnImport_ = new wxButton(this, wxID_ANY, "Импортировать");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnCheck_->SetToolTip("Прочитать файл и проверить ссылки, ничего не записывая в базу.");
    btnImport_->SetToolTip("Импорт одной транзакцией; при ошибке база останется как была.");

    bottom->Add(btnCheck_,  0, wxRIGHT, 6);
    bottom->Add(btnImport_, 0, wxRIGHT, 6);
    bottom->Add(btnClose_,  0);

    v->Add(bottom, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ImportRoutesDialog::onBrowseFolder, this, btnFolder_->GetId());
    Bind(wxEVT_BUTTON, &ImportRoutesDialog::onBrowseArchive, this, btnArchive_->GetId());
    Bind(wxEVT_BUTTON, &ImportRoutesDialog::onCheck, this, btnCheck_->GetId());
    Bind(wxEVT_BUTTON, &ImportRoutesDialog::onImport, this, btnImport_->GetId());
    Bind(wxEVT_BUTTON, &ImportRoutesDialog::onClose, this, wxID_CANCEL);
    createDicts_->Bind(wxEVT_CHECKBOX,
                       [this](wxCommandEvent&) { runValidation(); });

    btnImport_->Enable(false);
    btnCheck_->Enable(!path_.IsEmpty());
}

void ImportRoutesDialog::onBrowseFolder(wxCommandEvent&) {
    wxDirDialog dlg(this, "Выберите папку с картами", path_,
                    wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    path_ = dlg.GetPath();
    pathCtrl_->SetValue(path_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportRoutesDialog::onBrowseArchive(wxCommandEvent&) {
    wxFileDialog dlg(this, "Выберите архив с картами", wxEmptyString, wxEmptyString,
                     "Архив карт (*.zip)|*.zip|Все файлы (*.*)|*.*",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    path_ = dlg.GetPath();
    pathCtrl_->SetValue(path_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportRoutesDialog::onCheck(wxCommandEvent&) {
    runValidation();
}

void ImportRoutesDialog::runValidation() {
    validated_ = false;
    btnImport_->Enable(false);
    if (path_.IsEmpty()) return;

    RouteImportReport report;
    if (!importer_.validate(path_.utf8_string(), createDicts_->GetValue(), report)) {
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

void ImportRoutesDialog::fillTable(const RouteImportReport& r) {
    table_->DeleteAllItems();

    long id = table_->InsertItem(0, "Технологические карты");
    table_->SetItem(id, 1, "routes.csv");
    table_->SetItem(id, 2, wxString::Format("%d", r.routes.rows));
    table_->SetItem(id, 3, wxString::Format("%d", r.routes.skipped));
    if (r.routes.skipped > 0)
        table_->SetItemTextColour(id, wxColour(180, 60, 0));
}

void ImportRoutesDialog::showProblems(const RouteImportReport& r) {
    if (r.problems.empty()) {
        problemsCtrl_->SetValue("Проблем не найдено. Архив можно импортировать.");
        return;
    }

    wxString text = wxString::Format("Найдено проблем: %d\n\n",
                                     static_cast<int>(r.problems.size()));
    for (const auto& p : r.problems)
        text += "• " + p + "\n";
    problemsCtrl_->SetValue(text);
}

void ImportRoutesDialog::onImport(wxCommandEvent&) {
    if (path_.IsEmpty()) return;

    const RouteDuplicate dup = (dupRadio_->GetSelection() == 0)
                               ? RouteDuplicate::Overwrite
                               : RouteDuplicate::Skip;

    const int answer = wxMessageBox(
        wxString::Format(
            "Импортировать технологические карты из:\n%s\n\n"
            "Режим: %s\n"
            "Недостающие справочники: %s\n\n"
            "Карта ищется по паре «материал + название» и обновляется на месте. "
            "Операции ищутся по именам: режим и рецепт (материал + название); "
            "если рецепта нет в базе, карта пропускается с предупреждением. "
            "Импорт идёт одной транзакцией.",
            path_,
            dup == RouteDuplicate::Overwrite ? "перезаписать существующие"
                                             : "пропустить существующие",
            createDicts_->GetValue() ? "создавать" : "не создавать"),
        "Импорт технологических карт", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (answer != wxYES) return;

    RouteImportReport report;
    if (!importer_.run(path_.utf8_string(), dup, createDicts_->GetValue(), report)) {
        wxMessageBox("Импорт не выполнен:\n" + wxString::FromUTF8(importer_.lastError()),
                     "Импорт технологических карт", wxOK | wxICON_ERROR, this);
        return;
    }

    fillTable(report);
    showReport(report);
    runValidation();
}

void ImportRoutesDialog::showReport(const RouteImportReport& r) {
    wxString msg = wxString::Format(
        "Импорт завершён.\n\n"
        "Карт новых:        %d\n"
        "Карт обновлено:    %d\n"
        "Карт пропущено:    %d\n",
        r.routes.created, r.routes.updated, r.routes.skipped);

    if (!r.problems.empty())
        msg += wxString::Format("\nПроблем: %d. Подробности — под сводкой.",
                                static_cast<int>(r.problems.size()));

    wxMessageBox(msg, "Импорт технологических карт", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ImportRoutes,
        wxString::Format("Технологические карты: создано %d, обновлено %d, пропущено %d",
                         r.routes.created, r.routes.updated, r.routes.skipped));
    Logger::info(wxString::Format(
        "Импорт технологических карт: создано %d, обновлено %d, пропущено %d",
        r.routes.created, r.routes.updated, r.routes.skipped).ToStdString());
}

void ImportRoutesDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}
