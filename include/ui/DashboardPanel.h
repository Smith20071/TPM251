#pragma once
#include <wx/wx.h>
#include <array>
#include <vector>
#include "data/Models.h"
#include "modbus/DeviceState.h"
#include "ui/DeviceTile.h"

// ============================================================
//  Панель с плитками включённых печей.
//  Сетка строится автоматически по количеству печей:
//    1       -> 1x1
//    2       -> 1x2
//    3, 4    -> 2x2
//    5, 6    -> 2x3
//    7, 8    -> 2x4
//  Пустые ячейки — просто фон панели (без заглушек).
//  Если нет ни одной включённой печи — по центру текст-подсказка.
// ============================================================
class DashboardPanel : public wxPanel {
public:
    explicit DashboardPanel(wxWindow* parent);

    // Перестроить сетку по списку id включённых печей.
    // Вызывается при старте и после изменения в диалоге «Устройства».
    void refresh(const std::vector<int>& enabledDeviceIds);

    // Обновить состояние одной печи (из MainFrame::onDeviceState)
    void setDeviceState(const DeviceState& state);

    // Установить имя печи (из DeviceRepository)
    void setDeviceName(int deviceId, const wxString& name);

    // Заполнить график плитки историей из базы
    void preloadHistory(int deviceId,
                        const std::vector<std::pair<wxDateTime, double>>& points);

    // Разрешить/запретить обслуживание печи (галочка на плитке)
    void setServiceState(int deviceId, bool on);

    // Полоска восстановления связи на плитке
    void setLinkRecovery(int deviceId, bool active, bool expired,
                         int totalSec, const wxDateTime& since);

    // Иконка планировщика «Прогрев печи» на плитке
    void setWarmupState(int deviceId, int state, const wxString& tip);

private:
    void createTiles();
    void rebuildGrid(const std::vector<int>& ids);
    void forwardTileEvent(wxCommandEvent& event);

    // Все 8 плиток создаются один раз. Невидимые — просто скрыты.
    std::array<DeviceTile*, 8> tiles_{};

    // Центральный текст-подсказка, когда печей нет
    wxStaticText* emptyHint_ = nullptr;

    // Текущая сетка (пересоздаётся при refresh)
    wxGridSizer* grid_ = nullptr;

    // Список id, которые сейчас показаны
    std::vector<int> activeIds_;
};
