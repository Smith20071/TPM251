#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>
#include <wx/timectrl.h>
#include <vector>
#include "data/Models.h"
#include "data/Database.h"

// ============================================================
//  Диалог выбора запуска рецепта из журнала событий.
//  Показывает список событий «Запуск программы» (event_id = 42)
//  за выбранный диапазон «С»/«По».
//  По умолчанию — за последние history_depth_days дней.
// ============================================================
class SelectRunDialog : public wxDialog {
public:
    SelectRunDialog(wxWindow* parent,
                    Database& db,
                    int deviceId,
                    int historyDepthDays);

    // Результат (валиден после ShowModal() == wxID_OK)
    wxDateTime selectedFrom() const { return selectedFrom_; }
    wxDateTime selectedTo()   const { return selectedTo_; }

private:
    void createControls();
    void reloadList();
    void onApply(wxCommandEvent&);
    void onOk(wxCommandEvent&);
    void onCancel(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);

    // Заполнить «С»/«По» по выбранной строке:
    // «С» = время этой строки, «По» = время следующей (или now).
    void fillRangeFromSelection();

    Database& db_;
    int       deviceId_;
    int       historyDepthDays_;

    // Диапазон поиска
    wxDatePickerCtrl* dateFromCtrl_;
    wxTimePickerCtrl* timeFromCtrl_;
    wxDatePickerCtrl* dateToCtrl_;
    wxTimePickerCtrl* timeToCtrl_;

    wxListCtrl* list_;
    wxButton*   btnApply_;
    wxButton*   btnOk_;
    wxButton*   btnCancel_;

    // Результат
    wxDateTime selectedFrom_;
    wxDateTime selectedTo_;

    // Данные для списка: время и details
    struct RunEntry {
        wxDateTime  time;
        std::string details;
    };
    std::vector<RunEntry> runs_;
};