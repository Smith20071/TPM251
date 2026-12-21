#include "ui/ImportReferencesDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/statbox.h>
#include <wx/stdpaths.h>

#include "services/EventLog.h"
#include "utils/Logger.h"

ImportReferencesDialog::ImportReferencesDialog(wxWindow* parent,
                                               ReferenceImporter& importer,
                                               const wxString& defaultFolder)
    : wxDialog(parent, wxID_ANY, "Загрузка справочников (комплект)",
               wxDefaultPosition, wxSize(900, 640),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , importer_(importer)
    , folder_(defaultFolder)
{
    if (folder_.IsEmpty() || (!wxFileName::DirExists(folder_) &&
                              !wxFileName::FileExists(folder_))) {
        folder_.clear();
    }

    createControls();

    if (!folder_.IsEmpty()) {
        runValidation();
    }

    WindowState::attach(this, "dlg.import_refs",
                        wxSize(900, 640), wxSize(720, 500));
    HelpManager::bindF1(this, "import");
}

void ImportReferencesDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Папка комплекта ---
    wxBoxSizer* folderRow = new wxBoxSizer(wxHORIZONTAL);
    folderRow->Add(new wxStaticText(this, wxID_ANY, "Папка или архив:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    pathCtrl_ = new wxTextCtrl(this, wxID_ANY, folder_,
                               wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    pathCtrl_->SetToolTip("Папка или ZIP-архив с восемью CSV: materials, modes, cooling, "
                          "templates, template_steps, cards, points, zones.\n"
                          "Архив создаётся кнопкой «Экспорт справочников...».");
    folderRow->Add(pathCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnBrowse_ = new wxButton(this, wxID_ANY, "Папка...");
    btnBrowse_->SetToolTip("Выбрать папку с комплектом справочников.");
    folderRow->Add(btnBrowse_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnArchive_ = new wxButton(this, wxID_ANY, "Архив...");
    btnArchive_->SetToolTip("Выбрать ZIP-архив с комплектом справочников.");
    folderRow->Add(btnArchive_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(folderRow, 0, wxEXPAND | wxALL, 8);

    // --- Сводка по таблицам ---
    v->Add(new wxStaticText(this, wxID_ANY, "Сводка по таблицам:"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);

    table_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 200),
                            wxLC_REPORT | wxLC_SINGLE_SEL);
    table_->AppendColumn("Таблица",  wxLIST_FORMAT_LEFT, 200);
    table_->AppendColumn("Файл",     wxLIST_FORMAT_LEFT, 200);
    table_->AppendColumn("Строк",    wxLIST_FORMAT_RIGHT, 80);
    table_->AppendColumn("Пропущено", wxLIST_FORMAT_RIGHT, 100);
    v->Add(table_, 0, wxEXPAND | wxLEFT | wxRIGHT, 8);

    // --- Проблемы ---
    wxStaticBoxSizer* box = new wxStaticBoxSizer(wxVERTICAL, this, "Проблемы и пропуски");
    problemsCtrl_ = new wxTextCtrl(this, wxID_ANY, "",
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
    box->Add(problemsCtrl_, 1, wxEXPAND | wxALL, 6);
    v->Add(box, 1, wxEXPAND | wxALL, 8);

    // --- Режим дублей и кнопки ---
    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);

    const wxString dupChoices[] = { "Перезаписать существующие", "Пропустить существующие" };
    dupRadio_ = new wxRadioBox(this, wxID_ANY, "Если запись уже есть в базе",
                               wxDefaultPosition, wxDefaultSize,
                               2, dupChoices, 1, wxRA_SPECIFY_COLS);
    dupRadio_->SetToolTip("Перезаписать — обновить данные из файла. "
                          "Пропустить — оставить то, что уже есть в базе.");
    bottom->Add(dupRadio_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    bottom->AddStretchSpacer();

    btnCheck_  = new wxButton(this, wxID_ANY, "Проверить");
    btnImport_ = new wxButton(this, wxID_ANY, "Импортировать");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    btnCheck_->SetToolTip("Прочитать файлы и проверить ссылки, ничего не записывая в базу.");
    btnImport_->SetToolTip("Загрузить весь комплект одной транзакцией. "
                           "Если что-то не сойдётся — база останется как была.");

    bottom->Add(btnCheck_,  0, wxRIGHT, 6);
    bottom->Add(btnImport_, 0, wxRIGHT, 6);
    bottom->Add(btnClose_,  0);

    v->Add(bottom, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ImportReferencesDialog::onBrowse, this, btnBrowse_->GetId());
    Bind(wxEVT_BUTTON, &ImportReferencesDialog::onArchive, this, btnArchive_->GetId());
    Bind(wxEVT_BUTTON, &ImportReferencesDialog::onCheck,  this, btnCheck_->GetId());
    Bind(wxEVT_BUTTON, &ImportReferencesDialog::onImport, this, btnImport_->GetId());
    Bind(wxEVT_BUTTON, &ImportReferencesDialog::onClose,  this, wxID_CANCEL);

    btnImport_->Enable(false);
    btnCheck_->Enable(!folder_.IsEmpty());
}

void ImportReferencesDialog::onBrowse(wxCommandEvent&) {
    wxString startDir = folder_;
    if (!startDir.IsEmpty() && !wxFileName::DirExists(startDir))
        startDir = wxFileName(startDir).GetPath();
    if (startDir.IsEmpty() || !wxFileName::DirExists(startDir)) {
        wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
        startDir = exePath.GetPath() + wxFILE_SEP_PATH + "data";
    }

    wxDirDialog dlg(this, "Выберите папку с комплектом справочников",
                    startDir, wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;

    folder_ = dlg.GetPath();
    pathCtrl_->SetValue(folder_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportReferencesDialog::onArchive(wxCommandEvent&) {
    // Экспорт справочников по умолчанию сохраняет ZIP в data рядом с exe —
    // открываем диалог сразу там, чтобы архив был виден без поиска по дискам.
    wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
    wxString startDir = exePath.GetPath() + wxFILE_SEP_PATH + "data";
    if (!wxFileName::DirExists(startDir) && !folder_.IsEmpty()) {
        startDir = wxFileName::DirExists(folder_)
                       ? folder_ : wxFileName(folder_).GetPath();
    }
    wxFileDialog dlg(this, "Выберите архив с комплектом справочников",
                     startDir, wxEmptyString,
                     "Архив комплекта (*.zip)|*.zip|Все файлы (*.*)|*.*",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;

    folder_ = dlg.GetPath();
    pathCtrl_->SetValue(folder_);
    btnCheck_->Enable(true);
    runValidation();
}

void ImportReferencesDialog::onCheck(wxCommandEvent&) {
    runValidation();
}

void ImportReferencesDialog::runValidation() {
    validated_ = false;
    btnImport_->Enable(false);

    if (folder_.IsEmpty()) return;

    RefImportReport report;
    if (!importer_.validate(folder_.utf8_string(), report)) {
        table_->DeleteAllItems();
        problemsCtrl_->SetValue(
            "Не удалось прочитать комплект:\n" + wxString::FromUTF8(importer_.lastError()));
        return;
    }

    fillTable(report);
    showProblems(report);

    validated_ = true;
    btnImport_->Enable(true);
}

void ImportReferencesDialog::fillTable(const RefImportReport& r) {
    table_->DeleteAllItems();

    struct Row { const char* title; const char* file; const RefStat& stat; };
    const Row rows[] = {
        { "Материалы",        "materials.csv",      r.materials },
        { "Режимы",           "modes.csv",          r.modes },
        { "Среды охлаждения", "cooling.csv",        r.cooling },
        { "Шаблоны рецептов", "templates.csv",      r.templates },
        { "Шаги шаблонов",    "template_steps.csv", r.steps },
        { "Шаблон тех. карт", "cards.csv",          r.cards },
        { "Точки отпуска",    "points.csv",         r.points },
        { "Предупреждения",   "zones.csv",          r.zones },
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

void ImportReferencesDialog::showProblems(const RefImportReport& r) {
    if (r.problems.empty()) {
        problemsCtrl_->SetValue("Проблем не найдено. Комплект можно импортировать.");
        return;
    }

    wxString text = wxString::Format("Найдено проблем: %d\n\n",
                                     static_cast<int>(r.problems.size()));
    for (const auto& p : r.problems)
        text += "• " + p + "\n";
    problemsCtrl_->SetValue(text);
}

void ImportReferencesDialog::onImport(wxCommandEvent&) {
    if (folder_.IsEmpty()) return;

    const RefDuplicate dup = (dupRadio_->GetSelection() == 0)
                             ? RefDuplicate::Overwrite
                             : RefDuplicate::Skip;

    int answer = wxMessageBox(
        wxString::Format(
            "Загрузить весь комплект из папки или архива:\n%s\n\n"
            "Режим: %s\n\n"
            "Импорт выполняется одной транзакцией: если что-то не сойдётся, "
            "база останется как была.",
            folder_,
            dup == RefDuplicate::Overwrite ? "перезаписать существующие"
                                           : "пропустить существующие"),
        "Загрузка справочников", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (answer != wxYES) return;

    RefImportReport report;
    if (!importer_.run(folder_.utf8_string(), dup, report)) {
        wxMessageBox("Импорт не выполнен:\n" + wxString::FromUTF8(importer_.lastError()),
                     "Загрузка справочников", wxOK | wxICON_ERROR, this);
        return;
    }

    fillTable(report);
    showReport(report);
    runValidation();
}

void ImportReferencesDialog::showReport(const RefImportReport& r) {
    wxString msg = wxString::Format(
        "Импорт завершён.\n\n"
        "Создано записей:     %d\n"
        "Обновлено записей:   %d\n"
        "Пропущено записей:   %d\n\n"
        "Материалы: %d новых, %d обновлено\n"
        "Режимы: %d новых, %d обновлено\n"
        "Среды: %d новых, %d обновлено\n"
        "Шаблоны: %d новых, %d обновлено\n"
        "Карты: %d новых, %d обновлено\n"
        "Точки: %d новых, %d обновлено\n"
        "Предупреждения: %d новых, %d обновлено",
        r.createdTotal(), r.updatedTotal(), r.skippedTotal(),
        r.materials.created, r.materials.updated,
        r.modes.created, r.modes.updated,
        r.cooling.created, r.cooling.updated,
        r.templates.created, r.templates.updated,
        r.cards.created, r.cards.updated,
        r.points.created, r.points.updated,
        r.zones.created, r.zones.updated);

    if (!r.problems.empty()) {
        msg += wxString::Format("\n\nПропущено из-за проблем: %d.\n"
                                "Подробности — в списке проблем под сводкой.",
                                static_cast<int>(r.problems.size()));
    }

    wxMessageBox(msg, "Загрузка справочников", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ImportDone,
        wxString::Format("Комплект: создано %d, обновлено %d, пропущено %d, проблем %d",
            r.createdTotal(), r.updatedTotal(), r.skippedTotal(),
            static_cast<int>(r.problems.size())));

    Logger::info(wxString::Format(
        "Импорт комплекта справочников: создано %d, обновлено %d, пропущено %d, проблем %d",
        r.createdTotal(), r.updatedTotal(), r.skippedTotal(),
        static_cast<int>(r.problems.size())));
}

void ImportReferencesDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}
