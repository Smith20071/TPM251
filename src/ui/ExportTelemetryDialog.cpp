#include "ui/ExportTelemetryDialog.h"
#include "data/Database.h"
#include "services/TelemetryExporter.h"
#include "services/EventLog.h"
#include "utils/Logger.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

#include <sqlite3.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

ExportTelemetryDialog::ExportTelemetryDialog(wxWindow* parent, Database& db)
    : wxDialog(parent, wxID_ANY, "Экспорт телеметрии",
               wxDefaultPosition, wxSize(640, 380),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , db_(db)
{
    // Печи для списка
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db.handle(),
            "SELECT id, name FROM devices ORDER BY sort_order, id",
            -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            deviceIds_.push_back(sqlite3_column_int(st, 0));
            const unsigned char* n = sqlite3_column_text(st, 1);
            deviceNames_.push_back(n ? reinterpret_cast<const char*>(n) : "");
        }
        sqlite3_finalize(st);
    }

    dateFrom_ = wxDateTime::Now() - wxTimeSpan::Hours(24);
    dateTo_   = wxDateTime::Now();

    createControls();
    updatePeriodState();

    WindowState::attach(this, "dlg.export_telemetry",
                        wxSize(640, 380), wxSize(580, 330));
    HelpManager::bindF1(this, "telemetry");
}

void ExportTelemetryDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxFlexGridSizer* grid = new wxFlexGridSizer(5, 2, 8, 8);
    grid->AddGrowableCol(1, 1);

    // --- Печь ---
    grid->Add(new wxStaticText(this, wxID_ANY, "Печь:"), 0,
              wxALIGN_CENTER_VERTICAL);
    deviceChoice_ = new wxChoice(this, wxID_ANY);
    deviceChoice_->Append("Все печи");
    for (size_t i = 0; i < deviceIds_.size(); ++i)
        deviceChoice_->Append(wxString::Format("%d. %s", deviceIds_[i],
                                               wxString::FromUTF8(deviceNames_[i])));
    deviceChoice_->SetSelection(0);
    deviceChoice_->SetToolTip("Какую печь выгрузить. «Все печи» — в один файл, "
                              "с колонкой «Печь».");
    grid->Add(deviceChoice_, 1, wxEXPAND);

    // --- Весь период ---
    grid->Add(new wxStaticText(this, wxID_ANY, "Период:"), 0,
              wxALIGN_CENTER_VERTICAL);
    allPeriod_ = new wxCheckBox(this, wxID_ANY, "Весь период (вся история)");
    allPeriod_->SetValue(true);
    allPeriod_->SetToolTip("Снять галочку, чтобы указать даты «С» и «По».");
    grid->Add(allPeriod_, 0);

    // --- С ---
    grid->Add(new wxStaticText(this, wxID_ANY, "С:"), 0,
              wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* fromRow = new wxBoxSizer(wxHORIZONTAL);
    dateFromCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, dateFrom_);
    timeFromCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, dateFrom_);
    fromRow->Add(dateFromCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    fromRow->Add(timeFromCtrl_, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(fromRow, 1, wxEXPAND);

    // --- По ---
    grid->Add(new wxStaticText(this, wxID_ANY, "По:"), 0,
              wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* toRow = new wxBoxSizer(wxHORIZONTAL);
    dateToCtrl_ = new wxDatePickerCtrl(this, wxID_ANY, dateTo_);
    timeToCtrl_ = new wxTimePickerCtrl(this, wxID_ANY, dateTo_);
    toRow->Add(dateToCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    toRow->Add(timeToCtrl_, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(toRow, 1, wxEXPAND);

    // --- Файл ---
    grid->Add(new wxStaticText(this, wxID_ANY, "Файл:"), 0,
              wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* fileRow = new wxBoxSizer(wxHORIZONTAL);
    pathCtrl_ = new wxTextCtrl(this, wxID_ANY);
    fileRow->Add(pathCtrl_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    btnBrowse_ = new wxButton(this, wxID_ANY, "Обзор...");
    fileRow->Add(btnBrowse_, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(fileRow, 1, wxEXPAND);

    v->Add(grid, 0, wxEXPAND | wxALL, 12);

    // Путь по умолчанию: рядом с базой
    wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
    const wxString dataDir = exePath.GetPath() + wxFILE_SEP_PATH + "data";
    pathCtrl_->SetValue(dataDir + wxFILE_SEP_PATH +
        wxString::Format("Телеметрия_%s.csv", wxDateTime::Now().Format("%Y-%m-%d")));

    wxStaticText* hint = new wxStaticText(this, wxID_ANY,
        "Формат: CSV (UTF-8, разделитель ;). Колонки: Печь; Имя печи; Время; "
        "Температура; Уставка; Мощность.");
    hint->SetForegroundColour(wxColour(110, 110, 110));
    v->Add(hint, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);
    h->AddStretchSpacer();
    wxButton* btnCancel = new wxButton(this, wxID_CANCEL, "Отмена");
    wxButton* btnExport = new wxButton(this, wxID_OK, "Экспортировать");
    h->Add(btnExport, 0, wxRIGHT, 6);
    h->Add(btnCancel, 0);
    v->Add(h, 0, wxEXPAND | wxALL, 10);

    SetSizer(v);

    Bind(wxEVT_CHECKBOX, &ExportTelemetryDialog::onPeriodAll, this, allPeriod_->GetId());
    Bind(wxEVT_BUTTON, &ExportTelemetryDialog::onBrowse, this, btnBrowse_->GetId());
    Bind(wxEVT_BUTTON, &ExportTelemetryDialog::onExport, this, wxID_OK);
}

void ExportTelemetryDialog::updatePeriodState() {
    const bool all = allPeriod_->GetValue();
    dateFromCtrl_->Enable(!all);
    timeFromCtrl_->Enable(!all);
    dateToCtrl_->Enable(!all);
    timeToCtrl_->Enable(!all);
}

void ExportTelemetryDialog::onPeriodAll(wxCommandEvent&) {
    updatePeriodState();
}

void ExportTelemetryDialog::onBrowse(wxCommandEvent&) {
    wxFileDialog dlg(this, "Куда сохранить телеметрию",
                     wxEmptyString, pathCtrl_->GetValue(),
                     "CSV (*.csv)|*.csv|Все файлы (*.*)|*.*",
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;
    pathCtrl_->SetValue(dlg.GetPath());
}

void ExportTelemetryDialog::onExport(wxCommandEvent&) {
    wxString path = pathCtrl_->GetValue().Trim().Trim(false);
    if (path.IsEmpty()) {
        wxMessageBox("Укажите файл для сохранения.", "Экспорт телеметрии",
                     wxOK | wxICON_WARNING, this);
        return;
    }
    if (!path.Lower().EndsWith(".csv")) path += ".csv";

    int deviceId = 0;
    const int sel = deviceChoice_->GetSelection();
    if (sel > 0 && sel - 1 < static_cast<int>(deviceIds_.size()))
        deviceId = deviceIds_[sel - 1];

    std::string fromIso, toIso;
    if (!allPeriod_->GetValue()) {
        const wxDateTime from = wxDateTime(dateFromCtrl_->GetValue());
        const wxDateTime to   = wxDateTime(dateToCtrl_->GetValue());
        wxDateTime f = from;
        f.SetHour(timeFromCtrl_->GetValue().GetHour());
        f.SetMinute(timeFromCtrl_->GetValue().GetMinute());
        f.SetSecond(timeFromCtrl_->GetValue().GetSecond());
        wxDateTime t = to;
        t.SetHour(timeToCtrl_->GetValue().GetHour());
        t.SetMinute(timeToCtrl_->GetValue().GetMinute());
        t.SetSecond(timeToCtrl_->GetValue().GetSecond());

        if (f >= t) {
            wxMessageBox("Дата «С» должна быть раньше даты «По».",
                         "Экспорт телеметрии", wxOK | wxICON_WARNING, this);
            return;
        }
        fromIso = f.Format("%Y-%m-%d %H:%M:%S").ToStdString();
        toIso   = t.Format("%Y-%m-%d %H:%M:%S").ToStdString();
    }

    wxBusyCursor busy;
    TelemetryExporter exporter(db_);
    TelemetryExportReport rep;
    if (!exporter.run(path.utf8_string(), deviceId, fromIso, toIso, rep)) {
        wxMessageBox("Экспорт не выполнен:\n" + wxString::FromUTF8(exporter.lastError()),
                     "Экспорт телеметрии", wxOK | wxICON_ERROR, this);
        return;
    }

    wxMessageBox(wxString::Format(
        "Экспорт завершён.\n\nФайл:\n%s\n\nСтрок: %d\nПечей: %d",
        path, rep.rows, rep.devices),
        "Экспорт телеметрии", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::TelemetryExportDone,
        wxString::Format("Экспорт телеметрии: %s (%d строк, устройств %d)",
                         path, rep.rows, rep.devices));
    Logger::info(wxString::Format(
        "Экспорт телеметрии: %s, строк %d, печей %d",
        path, rep.rows, rep.devices).ToStdString());

    EndModal(wxID_OK);
}
