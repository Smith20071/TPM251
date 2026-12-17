#pragma once
#include <wx/wx.h>
#include "services/PrintForms.h"

// Окно предпросмотра печатной формы. Показывает страницы так, как они
// выйдут на A4, и даёт две кнопки: системная печать или сохранение в PDF.
class PrintPreviewDialog : public wxDialog {
public:
    PrintPreviewDialog(wxWindow* parent, PrintForms::Document doc);

private:
    void onPrint(wxCommandEvent&);
    void onSavePdf(wxCommandEvent&);

    PrintForms::Document doc_;
};

// Общая точка входа для списков рецептов и карт: собрать документ
// и показать предпросмотр. Возвращает после закрытия окна.
void showPrintPreview(wxWindow* parent, PrintForms::Document doc);
