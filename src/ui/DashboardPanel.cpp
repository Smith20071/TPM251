#include "ui/DashboardPanel.h"

// ============================================================
//  Конструктор
// ============================================================
DashboardPanel::DashboardPanel(wxWindow* parent)
    : wxPanel(parent, wxID_ANY)
{
    SetBackgroundColour(wxColour(220, 220, 225));

    // Подсказка «нет активных печей» — создаётся один раз, по умолчанию скрыта
    emptyHint_ = new wxStaticText(this, wxID_ANY,
        "Нет активных печей.\nВключите печи в меню Настройки - Устройства.");
    wxFont f = emptyHint_->GetFont();
    f.SetPointSize(12);
    f.SetStyle(wxFONTSTYLE_ITALIC);
    emptyHint_->SetFont(f);
    emptyHint_->SetForegroundColour(wxColour(100, 100, 100));
    emptyHint_->Hide();

    createTiles();

    // Пробрасываем события плиток наверх в MainFrame
    Bind(EVT_TILE_TELEMETRY_CLICKED, &DashboardPanel::forwardTileEvent, this);
    Bind(EVT_TILE_START_CLICKED,     &DashboardPanel::forwardTileEvent, this);
    Bind(EVT_TILE_START_FROM_STEP_CLICKED, &DashboardPanel::forwardTileEvent, this);
    Bind(EVT_TILE_STEP_EDIT_REQUESTED, &DashboardPanel::forwardTileEvent, this);
    Bind(EVT_TILE_STOP_CLICKED,      &DashboardPanel::forwardTileEvent, this);
    Bind(EVT_TILE_SERVICE_CHANGED,   &DashboardPanel::forwardTileEvent, this);
    Bind(EVT_TILE_WARMUP_CLICKED,    &DashboardPanel::forwardTileEvent, this);

    // Начальная пустая раскладка — покажет emptyHint
    rebuildGrid({});
}

void DashboardPanel::createTiles() {
    for (int i = 0; i < 8; ++i) {
        auto* tile = new DeviceTile(this, i + 1);
        tiles_[i] = tile;
        tile->Hide();
    }
}

// ============================================================
//  Перестройка сетки под новый список печей
// ============================================================
void DashboardPanel::refresh(const std::vector<int>& enabledDeviceIds) {
    activeIds_ = enabledDeviceIds;
    rebuildGrid(activeIds_);
}

void DashboardPanel::rebuildGrid(const std::vector<int>& ids) {
    Freeze();

    // 1. Отвязать и уничтожить старый sizer
    if (grid_) {
        SetSizer(nullptr, false);
        delete grid_;
        grid_ = nullptr;
    }

    // 2. Скрыть все плитки и подсказку
    for (auto* t : tiles_) {
        if (t) t->Hide();
    }
    if (emptyHint_) emptyHint_->Hide();

    // 3. Если печей нет — показать подсказку по центру
    if (ids.empty()) {
        if (emptyHint_) {
            emptyHint_->Show();
            wxBoxSizer* s = new wxBoxSizer(wxVERTICAL);
            s->AddStretchSpacer();
            s->Add(emptyHint_, 0, wxALIGN_CENTER_HORIZONTAL | wxALL, 20);
            s->AddStretchSpacer();
            SetSizer(s);
        }
        Layout();
        Thaw();
        Refresh();
        return;
    }

    // 4. Подсчёт рядов и колонок
    int n = static_cast<int>(ids.size());
    int rows, cols;
    if (n <= 2) { rows = 1; cols = n; }
    else        { rows = 2; cols = (n + 1) / 2; }

    // 5. Создать сетку и показать нужные плитки
    grid_ = new wxGridSizer(rows, cols, 4, 4);
    for (int id : ids) {
        if (id >= 1 && id <= 8) {
            grid_->Add(tiles_[id - 1], 1, wxEXPAND);
            tiles_[id - 1]->Show();
        }
    }
    SetSizer(grid_, true);
    Layout();
    Thaw();
    Refresh();
}

// ============================================================
//  Обновление данных плиток
// ============================================================
void DashboardPanel::setDeviceState(const DeviceState& state) {
    if (state.id < 1 || state.id > 8) return;
    auto* t = tiles_[state.id - 1];
    if (t) t->setState(state);
}

void DashboardPanel::setDeviceName(int deviceId, const wxString& name) {
    if (deviceId < 1 || deviceId > 8) return;
    auto* t = tiles_[deviceId - 1];
    if (t) t->setDeviceName(name);
}

void DashboardPanel::preloadHistory(
        int deviceId,
        const std::vector<std::pair<wxDateTime, double>>& points) {
    if (deviceId < 1 || deviceId > 8) return;
    auto* t = tiles_[deviceId - 1];
    if (t) t->preloadHistory(points);
}

void DashboardPanel::setServiceState(int deviceId, bool on) {
    if (deviceId < 1 || deviceId > 8) return;
    auto* t = tiles_[deviceId - 1];
    if (t) t->setService(on);
}

void DashboardPanel::setLinkRecovery(int deviceId, bool active, bool expired,
                                     int totalSec, const wxDateTime& since) {
    if (deviceId < 1 || deviceId > 8) return;
    auto* t = tiles_[deviceId - 1];
    if (t) t->setLinkRecovery(active, expired, totalSec, since);
}

void DashboardPanel::setWarmupState(int deviceId, int state, const wxString& tip) {
    if (deviceId < 1 || deviceId > 8) return;
    auto* t = tiles_[deviceId - 1];
    if (t) t->setWarmupState(state, tip);
}

// ============================================================
//  Проброс событий плиток наверх (в MainFrame)
// ============================================================
void DashboardPanel::forwardTileEvent(wxCommandEvent& event) {
    wxEventType type = event.GetEventType();
    wxCommandEvent out(type);
    out.SetInt(event.GetInt());
    // Номер программы («Старт 1/2/3») едет в extraLong — его тоже переносим,
    // иначе MainFrame не знает, какую программу запускать
    out.SetExtraLong(event.GetExtraLong());
    out.SetEventObject(event.GetEventObject());
    wxPostEvent(GetParent(), out);
}
