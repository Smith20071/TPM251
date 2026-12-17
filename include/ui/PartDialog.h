#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <vector>
#include "data/Models.h"
#include "data/PartRepository.h"
#include "data/MaterialRepository.h"
#include "data/ModeRepository.h"
#include "data/CoolingRepository.h"
#include "data/DefaultRepository.h"
#include "data/CurveRepository.h"
#include "data/ExclusionRepository.h"
#include "modbus/DeviceManager.h"

class PartDialog : public wxDialog {
public:
    // allowLoad = true  — режим «загрузка в печь»: выбор печи, программы и кнопка «Загрузить»
    // allowLoad = false — режим «выбор для карты»: кнопка «Выбрать», слот фиксирован
    PartDialog(wxWindow* parent,
               PartRepository&     repo,
               MaterialRepository& materials,
               ModeRepository&     modes,
               CoolingRepository&  cooling,
               DefaultRepository&  defaults,
               bool allowLoad = true,
               int  presetSlot = 0,       // 0 = выбор слота, 1-3 = фиксирован
               int  presetMaterialId = 0,  // 0 = все
               int  presetModeId = 0,      // 0 = все
               double presetThickness = 0.0,  // 0 = не подставлять (толщина из карты)
               int  presetHardness = 0,       // целевая твёрдость карты, 0 = нет
               int  presetPartId = 0,         // текущий рецепт строки карты, 0 = нет
               CurveRepository*     curves = nullptr,
               ExclusionRepository* exclusions = nullptr,
               DeviceManager*       devices = nullptr,
               const std::vector<Device>& furnaces = std::vector<Device>(),
               bool exportMode = false);   // режим «Экспорт рецептов»: только фильтр и выгрузка

    // Результат (валиден после ShowModal() == wxID_OK)
    const Part& selectedPart() const { return selectedPart_; }
    int         selectedSlot() const { return selectedSlot_; }
    int         selectedDeviceId() const { return selectedDeviceId_; }

private:
    void createControls();
    void reloadList();
    void applyFilters();
    void applySort();
    void fillList();
    void updateButtons();
    Part* selectedPartPtr();
    int  selectedId();                     // id выделенного рецепта или 0
    void selectById(int id, bool focus);   // выделить, прокрутить, (опц.) фокус

    void onAdd(wxCommandEvent&);
    void onCopy(wxCommandEvent&);
    void onEdit(wxCommandEvent&);
    void onRemove(wxCommandEvent&);
    void onClose(wxCommandEvent&);
    void onSelectionChanged(wxListEvent&);
    void onItemActivated(wxListEvent&);
    void onColumnClick(wxListEvent&);
    void onFilterChanged(wxCommandEvent&);
    void onFilterText(wxCommandEvent&);
    void onNotesDblClick(wxListEvent&);
    void onLoadClicked(wxCommandEvent&);
    void onExport(wxCommandEvent&);
    void onPrint(wxCommandEvent&);

    PartRepository&     repo_;
    MaterialRepository& materials_;
    ModeRepository&     modes_;
    CoolingRepository&  cooling_;
    DefaultRepository&  defaults_;

    bool allowLoad_;
    bool exportMode_ = false;
    int  presetSlot_;
    int  presetMaterialId_;
    int  presetModeId_;
    double presetThickness_;
    int  presetHardness_;
    int  presetPartId_;
    CurveRepository*     curves_;
    ExclusionRepository* exclusions_;
    DeviceManager*       devices_;
    std::vector<Device>  furnaces_;

    std::vector<Part>     allParts_;
    std::vector<Part>     filtered_;
    std::vector<Material> visibleMaterials_;
    std::vector<Mode>     visibleModes_;

    // UI
    wxTextCtrl*   nameFilter_;
    wxChoice*     materialFilter_;
    wxChoice*     modeFilter_;
    wxListCtrl*   list_;
    wxChoice*     slotChoice_;
    wxChoice*     furnaceChoice_;
    wxButton*     btnAdd_;
    wxButton*     btnCopy_;
    wxButton*     btnEdit_;
    wxButton*     btnRemove_;
    wxButton*     btnLoad_;
    wxButton*     btnClose_;
    wxButton*     btnExport_ = nullptr;
    wxButton*     btnPrint_  = nullptr;

    int  sortColumn_ = 0;
    bool sortAsc_    = true;

    Part selectedPart_;
    int  selectedSlot_ = 1;
    int  selectedDeviceId_ = 0;
};
