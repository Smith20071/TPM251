#include "ui/ImportDefaultsDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include "services/EventLog.h"
#include <wx/filedlg.h>
#include <wx/filename.h>

ImportDefaultsDialog::ImportDefaultsDialog(wxWindow* parent,
                                           CsvImporter& importer,
                                           const wxString& defaultPath)
    : wxDialog(parent, wxID_ANY, "Загрузка справочников",
               wxDefaultPosition, wxSize(800, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , importer_(importer)
    , defaultPath_(defaultPath)
{
    if (wxFileName::FileExists(defaultPath_)) {
        currentPath_ = defaultPath_;
    }

    createControls();

    if (!currentPath_.IsEmpty()) {
        loadPreview();
    }

    WindowState::attach(this, "dlg.import_defaults",
                        wxSize(800, 600), wxSize(640, 460));
    HelpManager::bindF1(this, "dictionaries/defaults");
}

void ImportDefaultsDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Верхняя часть: выбор файла ---
    wxBoxSizer* fileRow = new wxBoxSizer(wxHORIZONTAL);
    fileRow->Add(new wxStaticText(this, wxID_ANY, "Файл CSV:"),
                 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    pathCtrl_ = new wxTextCtrl(this, wxID_ANY, currentPath_,
                               wxDefaultPosition, wxDefaultSize,
                               wxTE_READONLY);
    pathCtrl_->SetToolTip("Полный путь к выбранному CSV-файлу.");
    fileRow->Add(pathCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    btnBrowse_ = new wxButton(this, wxID_ANY, "Обзор...");
    btnBrowse_->SetToolTip("Открыть диалог выбора файла. По умолчанию предлагается data/seed/standard_defaults.csv.");
    fileRow->Add(btnBrowse_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(fileRow, 0, wxEXPAND | wxALL, 8);

    // --- Предпросмотр ---
    v->Add(new wxStaticText(this, wxID_ANY, "Предпросмотр (первые 10 строк):"),
           0, wxLEFT | wxRIGHT | wxTOP, 8);

    previewList_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                  wxLC_REPORT | wxLC_SINGLE_SEL);
    previewList_->SetToolTip("Показывает первые 10 строк файла — проверьте, что данные читаются корректно.");
    previewList_->AppendColumn("Строка", wxLIST_FORMAT_RIGHT, 60);
    previewList_->AppendColumn("Марка", wxLIST_FORMAT_LEFT, 120);
    previewList_->AppendColumn("Режим", wxLIST_FORMAT_LEFT, 140);
    previewList_->AppendColumn("Имя шаблона", wxLIST_FORMAT_LEFT, 280);
    previewList_->AppendColumn("Шагов", wxLIST_FORMAT_RIGHT, 60);

    v->Add(previewList_, 1, wxEXPAND | wxALL, 8);

    // --- Сводка ---
    summaryText_ = new wxStaticText(this, wxID_ANY, "");
    summaryText_->SetForegroundColour(wxColour(60, 60, 60));
    v->Add(summaryText_, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // --- Кнопки ---
    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    btnImport_ = new wxButton(this, wxID_ANY, "Импортировать");
    btnImport_->SetToolTip("Запустить импорт. При совпадении имени шаблона будет предложено выбрать: перезаписать или пропустить.");
    btnClose_  = new wxButton(this, wxID_CANCEL, "Закрыть");

    h->AddStretchSpacer();
    h->Add(btnImport_, 0, wxRIGHT, 6);
    h->Add(btnClose_, 0);

    v->Add(h, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &ImportDefaultsDialog::onBrowse, this, btnBrowse_->GetId());
    Bind(wxEVT_BUTTON, &ImportDefaultsDialog::onImport, this, btnImport_->GetId());
    Bind(wxEVT_BUTTON, &ImportDefaultsDialog::onClose,  this, wxID_CANCEL);

    btnImport_->Enable(!currentPath_.IsEmpty());
}

void ImportDefaultsDialog::clearPreview() {
    previewList_->DeleteAllItems();
    summaryText_->SetLabel("");
    btnImport_->Enable(false);
}

void ImportDefaultsDialog::loadPreview() {
    clearPreview();

    if (currentPath_.IsEmpty() || !wxFileName::FileExists(currentPath_)) {
        summaryText_->SetLabel("Файл не найден.");
        return;
    }

    std::vector<ParsedRow> rows;
    ImportReport report;
    if (!importer_.previewRows(currentPath_.utf8_string(), rows, report)) {
        summaryText_->SetLabel(
            wxString::Format("Не удалось прочитать файл: %s",
                             wxString::FromUTF8(importer_.lastError())));
        return;
    }

    int shown = 0;
    for (const auto& r : rows) {
        if (shown >= 10) break;

        long id = previewList_->InsertItem(shown, wxString::Format("%d", r.lineNumber));
        previewList_->SetItem(id, 1, wxString::FromUTF8(r.material));
        previewList_->SetItem(id, 2, wxString::FromUTF8(r.mode));
        previewList_->SetItem(id, 3, wxString::FromUTF8(r.name));
        previewList_->SetItem(id, 4, wxString::Format("%d",
                                static_cast<int>(r.steps.size())));
        ++shown;
    }

    wxString summary = wxString::Format(
        "Всего строк для импорта: %d. Ошибок чтения: %d.",
        static_cast<int>(rows.size()), report.errors);

    if (!report.errorMessages.empty())
        summary += " (подробности в отчёте после импорта)";

    summaryText_->SetLabel(summary);

    btnImport_->Enable(!rows.empty());
}

void ImportDefaultsDialog::onBrowse(wxCommandEvent&) {
    wxFileDialog dlg(this, "Выберите CSV-файл со справочниками",
                     "", "",
                     "CSV файлы (*.csv)|*.csv|Все файлы (*.*)|*.*",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() == wxID_OK) {
        currentPath_ = dlg.GetPath();
        pathCtrl_->SetValue(currentPath_);
        loadPreview();
    }
}

void ImportDefaultsDialog::onImport(wxCommandEvent&) {
    if (currentPath_.IsEmpty()) return;

    int answer = wxMessageBox(
        "Если шаблон с таким именем уже существует в базе:\n\n"
        "«Да»     — перезаписать\n"
        "«Нет»    — пропустить (оставить старый)\n"
        "«Отмена» — отменить импорт",
        "Режим импорта",
        wxYES_NO | wxCANCEL | wxICON_QUESTION, this);

    DuplicateMode mode;
    if (answer == wxYES)          mode = DuplicateMode::OverwriteAll;
    else if (answer == wxNO)      mode = DuplicateMode::SkipAll;
    else                          return;

    ImportReport report;
    if (!importer_.run(currentPath_.utf8_string(), mode, report)) {
        wxMessageBox("Ошибка импорта:\n" + wxString::FromUTF8(importer_.lastError()),
                     "Импорт", wxOK | wxICON_ERROR, this);
        return;
    }

    showReport(report);
}

void ImportDefaultsDialog::showReport(const ImportReport& r) {
    wxString msg = wxString::Format(
        "Импорт завершён.\n\n"
        "Создано шаблонов: %d\n"
        "Перезаписано шаблонов: %d\n"
        "Пропущено (дубли/пустые имена): %d\n"
        "Создано материалов: %d\n"
        "Создано режимов: %d\n"
        "Создано сред охлаждения: %d\n"
        "Ошибок: %d",
        r.createdDefaults,
        r.overwrittenDefaults,
        r.skippedDefaults,
        r.createdMaterials,
        r.createdModes,
        r.createdCoolings,
        r.errors);

    if (!r.errorMessages.empty()) {
        msg += "\n\nПервые ошибки:\n";
        int shown = 0;
        for (const auto& e : r.errorMessages) {
            if (shown++ >= 10) {
                msg += wxString::Format("... и ещё %d\n",
                                        static_cast<int>(r.errorMessages.size()) - 10);
                break;
            }
            msg += "• " + e + "\n";
        }
    }

    wxMessageBox(msg, "Импорт справочников", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ImportDone,
        wxString::Format("Создано шаблонов: %d, перезаписано: %d, пропущено: %d, ошибок: %d",
            r.createdDefaults, r.overwrittenDefaults, r.skippedDefaults, r.errors));

    loadPreview();
}

void ImportDefaultsDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_OK);
}
