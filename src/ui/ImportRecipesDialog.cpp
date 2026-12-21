#include "ui/ImportRecipesDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/statbox.h>

#include "services/EventLog.h"
#include "utils/Logger.h"

ImportRecipesDialog::ImportRecipesDialog(wxWindow* parent,
                                         RecipeImporter& importer,
                                         const wxString& defaultPath)
    : wxDialog(parent, wxID_ANY, "Импорт рецептов",
               wxDefaultPosition, wxSize(900, 640),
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

    WindowState::attach(this, "dlg.import_recipes",
                        wxSize(900, 640), wxSize(720, 500));
    HelpManager::bindF1(this, "exchange");
}

void ImportRecipesDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxBoxSizer* pathRow = new wxBoxSizer(wxHORIZONTAL);
    pathRow->Add(new wxStaticText(this, wxID_ANY, "Архив или папка:"),
                 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    pathCtrl_ = new wxTextCtrl(this, wxID_ANY, path_,
                               wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    pathCtrl_->SetToolTip("ZIP-архив или папка с recipes.csv и recipe_steps.csv. "
                          "Файлы создаются экспортом из окна рецептов (меню Файл).");
    pathRow->Add(pathCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnFolder_ = new wxButton(this, wxID_ANY, "Папка...");
    pathRow->Add(btnFolder_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnArchive_ = new wxButton(this, wxID_ANY, "Архив...");
    btnArchive_->SetToolTip("Выбрать ZIP-архив с рецептами.");
    pathRow->Add(btnArchive_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(pathRow, 0, wxEXPAND | wxALL, 8);

    v->Add(new wxStaticText(this, wxID_ANY, "Сводка по таблицам:"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);

    table_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 130),
                            wxLC_REPORT | wxLC_SINGLE_SEL);
    table_->AppendColumn("Таблица",   wxLIST_FORMAT_LEFT, 200);
    table_->AppendColumn("Файл",      wxLIST_FORMAT_LEFT, 220);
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
    dupRadio_ = new wxRadioBox(this, wxID_ANY, "Если рецепт уже есть в базе",
                               wxDefaultPosition, wxDefaultSize,
                               2, dupChoices, 1, wxRA_SPECIFY_COLS);
    dupRadio_->SetToolTip("Рецепт ищется по паре «материал + название». "
                          "При обновлении его id не меняется, поэтому карты, "
                          "которые на него ссылаются, остаются рабочими.");
    bottom->Add(dupRadio_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    createDicts_ = new wxCheckBox(this, wxID_ANY,
        "Создавать недостающие справочники");
    createDicts_->SetValue(true);
    createDicts_->SetToolTip("Если в базе нет материала, режима или среды из рецепта — "
                             "создать их с тем же названием.");
    bottom->Add(createDicts_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    bottom->AddStretchSpacer();

    btnCheck_  = new wxButton(this, wxID_ANY, "Проверить");
    btnImport_ = new wxButton(this, wxID_ANY, "Импортировать");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnCheck_->SetToolTip("Прочитать файлы и проверить, ничего не записывая в базу.");
    btnImport_->SetToolTip("Импорт одной транзакцией; при ошибке база останется как была.");

    bottom->Add(btnCheck_,  0, wxRIGHT, 6);
    bottom->Add(btnImport_, 0, wxRIGHT, 6);
    bottom->Add(btnClose_,  0);

    v->Add(bottom, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ImportRecipesDialog::onBrowseFolder, this, btnFolder_->GetId());
    Bind(wxEVT_BUTTON, &ImportRecipesDialog::onBrowseArchive, this, btnArchive_->GetId());
    Bind(wxEVT_BUTTON, &ImportRecipesDialog::onCheck, this, btnCheck_->GetId());
    Bind(wxEVT_BUTTON, &ImportRecipesDialog::onImport, this, btnImport_->GetId());
    Bind(wxEVT_BUTTON, &ImportRecipesDialog::onClose, this, wxID_CANCEL);
    createDicts_->Bind(wxEVT_CHECKBOX,
                       [this](wxCommandEvent&) { runValidation(); });

    btnImport_->Enable(false);
    btnCheck_->Enable(!path_.IsEmpty());
}

void ImportRecipesDialog::onBrowseFolder(wxCommandEvent&) {
    wxDirDialog dlg(this, "Выберите папку с рецептами", path_,
                    wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    path_ = dlg.GetPath();
    pathCtrl_->SetValue(path_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportRecipesDialog::onBrowseArchive(wxCommandEvent&) {
    wxFileDialog dlg(this, "Выберите архив с рецептами", wxEmptyString, wxEmptyString,
                     "Архив рецептов (*.zip)|*.zip|Все файлы (*.*)|*.*",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    path_ = dlg.GetPath();
    pathCtrl_->SetValue(path_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportRecipesDialog::onCheck(wxCommandEvent&) {
    runValidation();
}

void ImportRecipesDialog::runValidation() {
    validated_ = false;
    btnImport_->Enable(false);
    if (path_.IsEmpty()) return;

    RecipeImportReport report;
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

void ImportRecipesDialog::fillTable(const RecipeImportReport& r) {
    table_->DeleteAllItems();

    struct Row { const char* title; const char* file; const RecipeImportStat& stat; };
    const Row rows[] = {
        { "Рецепты", "recipes.csv",      r.recipes },
        { "Шаги",    "recipe_steps.csv", r.steps },
    };

    long i = 0;
    for (const auto& row : rows) {
        long id = table_->InsertItem(i, wxString(row.title));
        table_->SetItem(id, 1, row.file);
        table_->SetItem(id, 2, wxString::Format("%d", row.stat.rows));
        table_->SetItem(id, 3, wxString::Format("%d", row.stat.skipped));
        if (row.stat.skipped > 0)
            table_->SetItemTextColour(id, wxColour(180, 60, 0));
        ++i;
    }
}

void ImportRecipesDialog::showProblems(const RecipeImportReport& r) {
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

void ImportRecipesDialog::onImport(wxCommandEvent&) {
    if (path_.IsEmpty()) return;

    const RecipeDuplicate dup = (dupRadio_->GetSelection() == 0)
                                ? RecipeDuplicate::Overwrite
                                : RecipeDuplicate::Skip;

    const int answer = wxMessageBox(
        wxString::Format(
            "Импортировать рецепты из:\n%s\n\n"
            "Режим: %s\n"
            "Недостающие справочники: %s\n\n"
            "Существующие рецепты ищутся по паре «материал + название» и обновляются "
            "на месте — их id не меняется, поэтому технологические карты не ломаются. "
            "Импорт идёт одной транзакцией.",
            path_,
            dup == RecipeDuplicate::Overwrite ? "перезаписать существующие"
                                              : "пропустить существующие",
            createDicts_->GetValue() ? "создавать" : "не создавать"),
        "Импорт рецептов", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (answer != wxYES) return;

    RecipeImportReport report;
    if (!importer_.run(path_.utf8_string(), dup, createDicts_->GetValue(), report)) {
        wxMessageBox("Импорт не выполнен:\n" + wxString::FromUTF8(importer_.lastError()),
                     "Импорт рецептов", wxOK | wxICON_ERROR, this);
        return;
    }

    fillTable(report);
    showReport(report);
    runValidation();
}

void ImportRecipesDialog::showReport(const RecipeImportReport& r) {
    wxString msg = wxString::Format(
        "Импорт завершён.\n\n"
        "Рецептов новых:        %d\n"
        "Рецептов обновлено:    %d\n"
        "Пропущено рецептов:    %d\n"
        "Шагов прочитано:       %d\n"
        "Шагов пропущено:       %d\n",
        r.recipes.created, r.recipes.updated, r.recipes.skipped,
        r.steps.rows, r.steps.skipped);

    if (!r.problems.empty())
        msg += wxString::Format("\nПроблем: %d. Подробности — под сводкой.",
                                static_cast<int>(r.problems.size()));

    wxMessageBox(msg, "Импорт рецептов", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ImportRecipes,
        wxString::Format("Рецепты: создано %d, обновлено %d, пропущено %d",
                         r.recipes.created, r.recipes.updated, r.recipes.skipped));
    Logger::info(wxString::Format(
        "Импорт рецептов: создано %d, обновлено %d, пропущено %d, шагов %d",
        r.recipes.created, r.recipes.updated, r.recipes.skipped, r.steps.rows).ToStdString());
}

void ImportRecipesDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}
