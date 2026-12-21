#include "ui/PrintPreviewDialog.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"

#include <wx/wx.h>
#include <wx/dcmemory.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/scrolwin.h>
#include <wx/statbmp.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#include <cmath>
#include <utility>
#include <vector>

namespace {
const double kPreviewScale = 1.5; // пикселей на пункт (≈108 dpi)
}

PrintPreviewDialog::PrintPreviewDialog(wxWindow* parent, PrintForms::Document doc)
    : wxDialog(parent, wxID_ANY, wxS("Предпросмотр печати"),
               wxDefaultPosition, wxSize(980, 900),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , doc_(std::move(doc))
{
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    wxStaticText* head = new wxStaticText(this, wxID_ANY, PrintForms::title(doc_));
    wxFont hf = head->GetFont();
    hf.SetPointSize(hf.GetPointSize() + 2);
    hf.MakeBold();
    head->SetFont(hf);
    v->Add(head, 0, wxLEFT | wxRIGHT | wxTOP, 12);

    wxScrolledWindow* scroll = new wxScrolledWindow(this, wxID_ANY,
        wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxHSCROLL);
    scroll->SetScrollRate(12, 12);
    scroll->SetBackgroundColour(wxColour(224, 227, 232));

    wxBoxSizer* vs = new wxBoxSizer(wxVERTICAL);
    const int pw = static_cast<int>(std::lround(595.28 * kPreviewScale));
    const int ph = static_cast<int>(std::lround(841.89 * kPreviewScale));

    for (const auto& page : doc_.pages) {
        wxBitmap bmp(pw, ph, 24);
        {
            wxMemoryDC mdc(bmp);
            mdc.SetBackground(*wxWHITE_BRUSH);
            mdc.Clear();
            PrintForms::renderPage(mdc, page, kPreviewScale, 0.0, 0.0);
            mdc.SelectObject(wxNullBitmap);
        }
        wxStaticBitmap* sb = new wxStaticBitmap(scroll, wxID_ANY, bmp);
        vs->Add(sb, 0, wxALIGN_CENTER_HORIZONTAL | wxALL, 16);
    }
    scroll->SetSizer(vs);
    scroll->FitInside();
    v->Add(scroll, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);
    wxString cnt = wxString::Format(wxS("Страниц: %d"), static_cast<int>(doc_.pages.size()));
    bottom->Add(new wxStaticText(this, wxID_ANY, cnt), 0, wxALIGN_CENTER_VERTICAL);
    bottom->AddStretchSpacer();

    wxButton* btnPrint = new wxButton(this, wxID_ANY, wxS("Печать..."));
    btnPrint->SetToolTip(wxS("Открыть системный диалог печати."));
    wxButton* btnPdf = new wxButton(this, wxID_ANY, wxS("Сохранить в PDF..."));
    btnPdf->SetToolTip(wxS("Сохранить этот документ в файл PDF напрямую, без PDF-принтера."));
    wxButton* btnClose = new wxButton(this, wxID_CANCEL, wxS("Закрыть"));

    bottom->Add(btnPrint, 0, wxRIGHT, 8);
    bottom->Add(btnPdf, 0, wxRIGHT, 8);
    bottom->Add(btnClose, 0);
    v->Add(bottom, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    SetSizer(v);
    Bind(wxEVT_BUTTON, &PrintPreviewDialog::onPrint, this, btnPrint->GetId());
    Bind(wxEVT_BUTTON, &PrintPreviewDialog::onSavePdf, this, btnPdf->GetId());

    WindowState::attach(this, "dlg.print_preview", wxSize(980, 900), wxSize(760, 600));
    Centre();
    // Один и тот же предпросмотр открывается из рецептов и из карт:
    // страница справки — по виду печатной формы.
    HelpManager::bindF1(this, doc_.isRoute ? "routes" : "recipes");
}

void PrintPreviewDialog::onPrint(wxCommandEvent&) {
    PrintForms::print(this, doc_);
}

void PrintPreviewDialog::onSavePdf(wxCommandEvent&) {
    static wxString lastDir;

    wxString dir = lastDir;
    if (dir.IsEmpty() || !wxDirExists(dir))
        dir = wxStandardPaths::Get().GetDocumentsDir();

    wxFileDialog fd(this, wxS("Сохранить документ в PDF"), dir,
                    PrintForms::suggestedFileName(doc_),
                    wxS("PDF-файлы (*.pdf)|*.pdf"),
                    wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (fd.ShowModal() != wxID_OK) return;

    wxString path = fd.GetPath();
    if (!path.Lower().EndsWith(wxS(".pdf"))) path += wxS(".pdf");

    wxString error;
    if (!PrintForms::savePdf(doc_, path, error)) {
        wxMessageBox(wxS("Не удалось сохранить PDF:\n") + error,
                     wxS("Сохранение PDF"), wxOK | wxICON_ERROR, this);
        return;
    }

    lastDir = wxFileName(path).GetPath();

    const int answer = wxMessageBox(
        wxS("PDF сохранён:\n") + path + wxS("\n\nОткрыть файл?"),
        wxS("Сохранение PDF"), wxYES_NO | wxNO_DEFAULT | wxICON_INFORMATION, this);
    if (answer == wxYES) {
        if (!wxLaunchDefaultApplication(path)) {
            wxMessageBox(wxS("Не удалось открыть файл:\n") + path,
                         wxS("Сохранение PDF"), wxOK | wxICON_WARNING, this);
        }
    }
}

void showPrintPreview(wxWindow* parent, PrintForms::Document doc) {
    PrintPreviewDialog dlg(parent, std::move(doc));
    dlg.ShowModal();
}
