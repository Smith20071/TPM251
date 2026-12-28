#include "ui/PartDialog.h"
#include "ui/NotesView.h"
#include "ui/SelectDefaultDialog.h"
#include "ui/PrintPreviewDialog.h"
#include "services/EventLog.h"
#include "services/ExclusionWarnings.h"
#include "services/RecipeExporter.h"
#include "services/PrintForms.h"
#include "data/CurveRepository.h"
#include "data/ExclusionRepository.h"
#include "utils/Logger.h"
#include "utils/WindowState.h"
#include "utils/HelpManager.h"
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <wx/notebook.h>
#include <wx/dcbuffer.h>
#include <wx/listbox.h>
#include <wx/stopwatch.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

// ============================================================
//  Вспомогательный диалог: редактирование одного рецепта
// ============================================================
namespace {

constexpr int kMaxSteps = 5;

int calcStepTime(int minVal, double coeff, double thickness) {
    if (thickness <= 0.0) return minVal;
    if (coeff <= 0.0)     return minVal;
    int calc = static_cast<int>(std::round(coeff * thickness));
    return std::max(minVal, calc);
}

// Какую печь показать выбранной: первую, с которой сейчас есть связь.
// Если связи нет ни с одной, остаётся первая по порядку (как было раньше):
// печь всё равно можно выбрать вручную, а «нет связи» видно по ошибке при
// отправке.
int pickFurnaceIndex(const std::vector<Device>& furnaces, DeviceManager* devices) {
    if (furnaces.empty()) return -1;
    if (devices) {
        for (size_t i = 0; i < furnaces.size(); ++i)
            if (devices->getState(furnaces[i].id).connected)
                return static_cast<int>(i);
    }
    return 0;
}

// ============================================================
//  График «температура отпуска -> твёрдость»
//  Рисуется по справочным точкам, красным отмечаются
//  запрещённые зоны (это предупреждение, а не запрет).
// ============================================================
class CurvePanel : public wxPanel {
public:
    explicit CurvePanel(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(-1, 150))
    {
        SetBackgroundColour(*wxWHITE);
        Bind(wxEVT_PAINT, &CurvePanel::onPaint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
        Bind(wxEVT_LEFT_DOWN, &CurvePanel::onLeftDown, this);
        Bind(wxEVT_MOTION, &CurvePanel::onMouseMove, this);
        Bind(wxEVT_LEFT_UP, &CurvePanel::onLeftUp, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, &CurvePanel::onCaptureLost, this);
    }

    void setData(std::vector<CurvePoint> points, std::vector<Exclusion> zones) {
        points_ = std::move(points);
        zones_  = std::move(zones);
        markHrc_ = 0;
        markTemp_ = 0;
        lastPicked_ = -1;
        dragging_ = false;
        plotRect_ = wxRect();
        Refresh();
    }

    void setSelection(int hrc, int temp) {
        markHrc_ = hrc;
        markTemp_ = temp;
        Refresh();
    }

    void clearSelection() {
        markHrc_ = 0;
        markTemp_ = 0;
        Refresh();
    }

    void setPickHandler(std::function<void(int)> handler) {
        pickHandler_ = std::move(handler);
    }

    // Прямоугольник области графика (обновляется при отрисовке).
    wxRect plotArea() const { return plotRect_; }
    int viewTempMin() const { return tMin_; }
    int viewTempMax() const { return tMax_; }
    double viewHardnessMin() const { return hMin_; }
    double viewHardnessMax() const { return hMax_; }

private:
    void onLeftDown(wxMouseEvent& e) {
        if (points_.size() < 2 || !plotRect_.Contains(e.GetPosition())) {
            e.Skip();
            return;
        }
        dragging_ = true;
        lastPicked_ = -1;
        if (!HasCapture()) CaptureMouse();
        pickAtY(e.GetY(), true);
    }

    void onMouseMove(wxMouseEvent& e) {
        if (dragging_) {
            pickAtY(e.GetY(), false);
            return;
        }
        SetCursor(plotRect_.Contains(e.GetPosition())
                      ? wxCursor(wxCURSOR_HAND)
                      : wxCursor(wxCURSOR_ARROW));
        e.Skip();
    }

    void onLeftUp(wxMouseEvent& e) {
        if (dragging_) {
            dragging_ = false;
            if (HasCapture()) ReleaseMouse();
        }
        e.Skip();
    }

    void onCaptureLost(wxMouseCaptureLostEvent&) {
        dragging_ = false;
    }

    // Мышь выбирает твёрдость (ось Y), а температура (ось X) получается
    // расчётом. Поэтому курсор и полоса выбора — горизонтальные.
    void pickAtY(int y, bool force) {
        if (!pickHandler_ || points_.size() < 2) return;
        const double frac = std::max(0.0, std::min(1.0,
            static_cast<double>(plotRect_.GetBottom() - y) /
                std::max(1, plotRect_.height - 1)));
        const double wanted = hMin_ + frac * (hMax_ - hMin_);

        double actualMin = points_.front().hardness;
        double actualMax = points_.front().hardness;
        for (const auto& p : points_) {
            actualMin = std::min(actualMin, p.hardness);
            actualMax = std::max(actualMax, p.hardness);
        }
        int lo = static_cast<int>(std::ceil(actualMin - 1e-9));
        int hi = static_cast<int>(std::floor(actualMax + 1e-9));
        if (lo > hi) lo = hi = static_cast<int>(std::lround((actualMin + actualMax) / 2.0));
        const int hrc = std::max(lo, std::min(hi, static_cast<int>(std::lround(wanted))));
        if (!force && hrc == lastPicked_) return;
        lastPicked_ = hrc;
        pickHandler_(hrc);
    }

    void onPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(*wxWHITE_BRUSH);
        dc.Clear();

        const wxSize sz = GetClientSize();
        const int left = 56, right = 16, top = 18, bottom = 36;
        const int w = sz.x - left - right;
        const int h = sz.y - top - bottom;
        if (w < 80 || h < 60) {
            plotRect_ = wxRect();
            return;
        }

        if (points_.size() < 2) {
            plotRect_ = wxRect();
            dc.SetTextForeground(wxColour(120, 120, 120));
            dc.DrawText(points_.empty()
                            ? "Для этой марки нет справочных точек"
                            : "Для расчёта нужно минимум две точки — есть только одна",
                        left, top + h / 2);
            return;
        }

        // По X показываем весь материал целиком и все его предупреждающие
        // зоны, а справа оставляем запас за самой высокой известной точкой:
        // реальный отпуск может быть и выше 650 °C.
        int tMin = points_.front().temp;
        int tMax = points_.back().temp;
        for (const auto& z : zones_) {
            tMin = std::min(tMin, z.temp_from);
            tMax = std::max(tMax, z.temp_to);
        }
        double hMin = points_.front().hardness;
        double hMax = points_.front().hardness;
        for (const auto& p : points_) {
            hMin = std::min(hMin, p.hardness);
            hMax = std::max(hMax, p.hardness);
        }
        tMin = std::max(0, tMin - 20);
        tMax += 100;
        hMin = std::floor(hMin) - 2.0;
        hMax = std::ceil(hMax) + 2.0;
        if (hMax - hMin < 6.0) { hMin -= 3.0; hMax += 3.0; }
        hMin_ = hMin;
        hMax_ = hMax;
        tMin_ = tMin;
        tMax_ = tMax;
        plotRect_ = wxRect(left, top, w, h);

        auto xOf = [&](int temp) {
            return left + (temp - tMin) * w / std::max(1, tMax - tMin);
        };
        auto yOf = [&](double hrc) {
            return top + h - static_cast<int>((hrc - hMin) * h / (hMax - hMin));
        };

        // запрещённые и условно опасные зоны
        for (const auto& z : zones_) {
            const int a = std::max(tMin, z.temp_from);
            const int b = std::min(tMax, z.temp_to);
            if (a >= b) continue;
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(wxColour(255, 225, 225)));
            dc.DrawRectangle(xOf(a), top, xOf(b) - xOf(a), h);
        }

        // сетка
        dc.SetPen(wxPen(wxColour(215, 215, 215)));
        for (int t = ((tMin + 49) / 50) * 50; t <= tMax; t += 50) {
            const int x = xOf(t);
            dc.DrawLine(x, top, x, top + h);
            dc.SetTextForeground(wxColour(80, 80, 80));
            dc.DrawText(wxString::Format("%d", t), x - 10, top + h + 8);
        }
        for (int hrc = static_cast<int>(hMin); hrc <= static_cast<int>(hMax); hrc += 5) {
            const int y = yOf(hrc);
            dc.DrawLine(left, y, left + w, y);
            dc.SetTextForeground(wxColour(80, 80, 80));
            dc.DrawText(wxString::Format("%d", hrc), 10, y - 7);
        }

        dc.SetPen(*wxBLACK_PEN);
        dc.DrawLine(left, top, left, top + h);
        dc.DrawLine(left, top + h, left + w, top + h);

        dc.SetTextForeground(*wxBLACK);
        dc.DrawText("Температура отпуска, °C", left + w / 2 - 70, top + h + 20);
        dc.DrawText("HRC", 10, top - 14);

        // кривая по точкам
        dc.SetPen(wxPen(wxColour(30, 90, 200), 2));
        for (size_t i = 0; i + 1 < points_.size(); ++i) {
            dc.DrawLine(xOf(points_[i].temp), yOf(points_[i].hardness),
                        xOf(points_[i + 1].temp), yOf(points_[i + 1].hardness));
        }
        dc.SetPen(wxPen(wxColour(30, 90, 200)));
        dc.SetBrush(wxBrush(wxColour(30, 90, 200)));
        for (const auto& p : points_)
            dc.DrawCircle(xOf(p.temp), yOf(p.hardness), 4);

        // Выбор целевой твёрдости: горизонтальная полоса на уровне HRC и
        // точка пересечения с кривой. Температура читается по оси X и
        // подписывается у точки.
        if (markHrc_ > 0) {
            const wxColour red(200, 0, 0);
            const int yy = yOf(markHrc_);
            dc.SetPen(wxPen(red, 1, wxPENSTYLE_SHORT_DASH));
            dc.DrawLine(left, yy, left + w, yy);
            dc.SetTextForeground(red);
            dc.SetFont(wxFont(8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                              wxFONTWEIGHT_BOLD));
            const wxString hLabel = wxString::Format("Цель %d HRC", markHrc_);
            const wxSize hs = dc.GetTextExtent(hLabel);
            dc.DrawText(hLabel, left + 6,
                        (yy - hs.y - 3 >= top + 2) ? yy - hs.y - 3 : yy + 3);

            if (markTemp_ > 0) {
                const int x = xOf(markTemp_);
                if (x >= left && x <= left + w) {
                    dc.SetPen(wxPen(red, 2));
                    dc.SetBrush(wxBrush(red));
                    dc.DrawCircle(x, yy, 4);
                    const wxString tLabel = wxString::Format("%d °C", markTemp_);
                    const wxSize ts = dc.GetTextExtent(tLabel);
                    int tx = x + 8;
                    if (tx + ts.x > left + w - 2) tx = x - ts.x - 8;
                    int ty = yy - ts.y - 6;
                    if (ty < top + 2) ty = yy + 4;
                    dc.DrawText(tLabel, tx, ty);
                }
            }
        }
    }

    std::vector<CurvePoint> points_;
    std::vector<Exclusion>  zones_;
    std::function<void(int)> pickHandler_;
    wxRect plotRect_;
    int tMin_ = 0;
    int tMax_ = 0;
    double hMin_ = 0.0;
    double hMax_ = 1.0;
    int markHrc_ = 0;
    int markTemp_ = 0;
    int lastPicked_ = -1;
    bool dragging_ = false;
};

// ============================================================
//  «Шаги из печи»: выбрать печь и программу (слот), посмотреть,
//  сколько шагов в каждом слоте, при необходимости перечитать
//  программы из прибора.
// ============================================================
class StepsFromFurnaceDialog : public wxDialog {
public:
    StepsFromFurnaceDialog(wxWindow* parent, DeviceManager* devices,
                           const std::vector<Device>& furnaces)
        : wxDialog(parent, wxID_ANY, "Шаги из устройства",
                   wxDefaultPosition, wxSize(600, 400),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
        , devices_(devices)
        , furnaces_(furnaces)
    {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(new wxStaticText(this, wxID_ANY, "Устройство:"), 0,
                 wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

        furnaceChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& d : furnaces_)
            furnaceChoice_->Append(
                wxString::Format("%d. %s", d.id, wxString::FromUTF8(d.name)));
        if (!furnaces_.empty()) furnaceChoice_->SetSelection(0);
        row->Add(furnaceChoice_, 1, wxALIGN_CENTER_VERTICAL);
        v->Add(row, 0, wxEXPAND | wxALL, 12);

        v->Add(new wxStaticText(this, wxID_ANY, "Программа (слот прибора):"),
               0, wxLEFT | wxRIGHT, 12);

        slotList_ = new wxListBox(this, wxID_ANY, wxDefaultPosition,
                                  wxSize(-1, 110));
        v->Add(slotList_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

        wxBoxSizer* btns = new wxBoxSizer(wxHORIZONTAL);
        btnRead_ = new wxButton(this, wxID_ANY, "Прочитать из устройства");
        btnRead_->SetToolTip("Перечитать все три программы из прибора.");
        btns->Add(btnRead_, 0, wxRIGHT, 6);
        btns->AddStretchSpacer();
        btns->Add(new wxButton(this, wxID_CANCEL, "Отмена"), 0, wxRIGHT, 6);
        btns->Add(new wxButton(this, wxID_OK, "Взять шаги"), 0);
        v->Add(btns, 0, wxEXPAND | wxALL, 12);

        SetSizer(v);

        Bind(wxEVT_CHOICE,  &StepsFromFurnaceDialog::onFurnaceChanged, this,
             furnaceChoice_->GetId());
        Bind(wxEVT_LISTBOX, &StepsFromFurnaceDialog::onSlotChanged, this,
             slotList_->GetId());
        Bind(wxEVT_BUTTON,  &StepsFromFurnaceDialog::onRead, this,
             btnRead_->GetId());
        Bind(wxEVT_BUTTON,  &StepsFromFurnaceDialog::onOk, this, wxID_OK);

        refresh();
        updateOk();
        CentreOnParent();
        HelpManager::bindF1(this, "recipes");
    }

    int deviceId() const { return currentDeviceId(); }
    int selectedSlot() const { return slotList_->GetSelection() + 1; }

    std::vector<Step> steps() const {
        const int slot = slotList_->GetSelection();
        if (slot < 0 || slot >= static_cast<int>(steps_.size())) return {};
        return steps_[slot];
    }

private:
    int currentDeviceId() const {
        const int sel = furnaceChoice_->GetSelection();
        if (sel < 0 || sel >= static_cast<int>(furnaces_.size())) return 0;
        return furnaces_[sel].id;
    }

    void refresh() {
        const DeviceState st = devices_
            ? devices_->getState(currentDeviceId())
            : DeviceState();

        steps_.assign(3, std::vector<Step>());
        const int keep = slotList_->GetSelection();

        slotList_->Clear();
        for (int k = 0; k < 3; ++k) {
            steps_[k] = st.slotSteps[k];

            int n = 0;
            wxString first;
            for (const auto& s : steps_[k])
                if (s.temp > 0) {
                    if (n == 0)
                        first = wxString::Format("%d/%d/%d",
                                                 s.temp, s.rate_min, s.hold_min);
                    ++n;
                }

            wxString text = wxString::Format("ПРГ %d — ", k + 1);
            if (!st.connected)
                text += "устройство не на связи";
            else if (n == 0)
                text += "шагов нет (слот пуст или не прочитан)";
            else
                text += wxString::Format("шагов: %d, первый %s%s", n, first,
                                         n > 1 ? ", ..." : "");

            slotList_->Append(text);
        }

        if (keep >= 0 && keep < static_cast<int>(slotList_->GetCount()))
            slotList_->SetSelection(keep);
        else if (slotList_->GetCount() > 0)
            slotList_->SetSelection(0);
    }

    void updateOk() {
        wxWindow* ok = FindWindow(wxID_OK);
        if (!ok) return;

        const int slot = slotList_->GetSelection();
        bool has = false;
        if (slot >= 0 && slot < static_cast<int>(steps_.size()))
            for (const auto& s : steps_[slot])
                if (s.temp > 0) { has = true; break; }

        ok->Enable(has);
    }

    void onFurnaceChanged(wxCommandEvent&) {
        refresh();
        updateOk();
    }

    void onSlotChanged(wxCommandEvent&) {
        updateOk();
    }

    void onRead(wxCommandEvent&) {
        const int id = currentDeviceId();
        if (id <= 0 || !devices_) return;

        DeviceCommand cmd;
        cmd.type = CommandType::ReadConfig;
        devices_->sendCommand(id, cmd);

        // Ждём, пока поток канала прочитает программы. Модальное окно,
        // поэтому прокручиваем очередь событий, чтобы окно не «залипало».
        wxBusyCursor busy;
        wxStopWatch sw;
        while (sw.Time() < 2500) {
            wxYield();
            wxMilliSleep(50);
        }

        refresh();
        updateOk();
    }

    void onOk(wxCommandEvent&) {
        const int slot = slotList_->GetSelection();
        bool has = false;
        if (slot >= 0 && slot < static_cast<int>(steps_.size()))
            for (const auto& s : steps_[slot])
                if (s.temp > 0) { has = true; break; }

        if (!has) {
            wxMessageBox("В выбранной программе нет шагов.", "Шаги из устройства",
                         wxOK | wxICON_INFORMATION, this);
            return;
        }
        EndModal(wxID_OK);
    }

    DeviceManager*                 devices_ = nullptr;
    std::vector<Device>            furnaces_;
    std::vector<std::vector<Step>> steps_;

    wxChoice*  furnaceChoice_ = nullptr;
    wxListBox* slotList_ = nullptr;
    wxButton*  btnRead_ = nullptr;
};

class EditPartDialog : public wxDialog {
public:
    EditPartDialog(wxWindow* parent, Part& p, bool isNew,
                   MaterialRepository& materials,
                   ModeRepository& modes,
                   CoolingRepository& cooling,
                   DefaultRepository& defaults,
                   bool selectNameFirst = false,
                   int  presetMaterialId = 0,
                   int  presetModeId = 0,
                   double presetThickness = 0.0,
                   int  presetHardness = 0,
                   CurveRepository* curves = nullptr,
                   ExclusionRepository* exclusions = nullptr,
                   bool allowLoad = true,
                   DeviceManager* devices = nullptr,
                   const std::vector<Device>& furnaces = std::vector<Device>())
        : wxDialog(parent, wxID_ANY,
                   isNew ? "Новый рецепт" : "Редактирование рецепта",
                   wxDefaultPosition, wxSize(880, 720),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
        , p_(p)
        , isNew_(isNew)
        , allowLoad_(allowLoad)
        , devices_(devices)
        , furnaces_(furnaces)
        , defaults_(defaults)
        , presetMaterialId_(presetMaterialId)
        , presetModeId_(presetModeId)
        , presetThickness_(presetThickness)
        , presetHardness_(presetHardness)
        , curves_(curves)
        , exclusions_(exclusions)
    {
        materials.listVisible(materials_);
        modes.listVisible(modes_);
        cooling.listVisible(cooling_);

        createControls();
        fillFromPart(p_);

        // Новый рецепт, созданный из карты: подставляем материал и режим
        // той операции, ради которой его открыли.
        if (p_.material_id == 0 && presetMaterialId_ > 0)
            selectMaterialById(presetMaterialId_);
        if (p_.mode_id == 0 && presetModeId_ > 0)
            selectModeById(presetModeId_);
        // Толщина карты — только как подсказка для нового рецепта
        if (p_.thickness <= 0.0 && presetThickness_ > 0.0)
            thicknessCtrl_->SetValue(presetThickness_);

        updatePointsTab();
        WindowState::attach(this, "dlg.edit_part",
                            wxSize(880, 720), wxSize(760, 720));
        HelpManager::bindF1(this, "recipes");

        if (selectNameFirst) {
            nameCtrl_->SelectAll();
        }
    }

private:
    void createControls() {
        wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* top = new wxFlexGridSizer(6, 2, 8, 8);
        top->AddGrowableCol(1, 1);

        top->Add(new wxStaticText(this, wxID_ANY, "Название:"),
                 0, wxALIGN_CENTER_VERTICAL);
        nameCtrl_ = new wxTextCtrl(this, wxID_ANY);
        nameCtrl_->SetToolTip("Уникальное имя рецепта. Например: Матрица Ф30 40Х или Ст45 v2.");
        top->Add(nameCtrl_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                 0, wxALIGN_CENTER_VERTICAL);
        materialChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : materials_)
            materialChoice_->Append(wxString::FromUTF8(m.name));
        materialChoice_->SetToolTip("Марка стали. Рецепт привязан к конкретному материалу.");
        top->Add(materialChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
                 0, wxALIGN_CENTER_VERTICAL);
        modeChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& m : modes_)
            modeChoice_->Append(wxString::FromUTF8(m.name));
        modeChoice_->SetToolTip("Тип операции: закалка, отпуск, отжиг, нормализация.");
        top->Add(modeChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Среда охлаждения:"),
                 0, wxALIGN_CENTER_VERTICAL);
        coolingChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& c : cooling_)
            coolingChoice_->Append(wxString::FromUTF8(c.name));
        coolingChoice_->SetToolTip("Что использовать для охлаждения после нагрева: вода, масло, воздух, с печью.");
        top->Add(coolingChoice_, 1, wxEXPAND);

        top->Add(new wxStaticText(this, wxID_ANY, "Толщина, мм:"),
                 0, wxALIGN_CENTER_VERTICAL);
        thicknessCtrl_ = new wxSpinCtrlDouble(this, wxID_ANY, wxEmptyString,
                                              wxDefaultPosition, wxDefaultSize,
                                              wxSP_ARROW_KEYS, 0.0, 500.0, 0.0, 0.1);
        thicknessCtrl_->SetDigits(1);
        thicknessCtrl_->SetToolTip(
            "Толщина детали в мм. Используется для расчёта времени при загрузке "
            "шагов из справочника: время = max(минимум, коэффициент * толщина). "
            "0 = не указана (будут взяты минимальные времена).");
        top->Add(thicknessCtrl_, 0);

        top->Add(new wxStaticText(this, wxID_ANY, "Примечание:"),
                 0, wxALIGN_TOP);
        notesField_ = new NotesField(this, wxSize(-1, 120));
        top->Add(notesField_, 1, wxEXPAND);

        v->Add(top, 0, wxEXPAND | wxALL, 12);

        // --- Закладки: «Шаги» и (по extra_tab режима) «Точки» ---
        notebook_ = new wxNotebook(this, wxID_ANY);

        stepsPage_ = new wxPanel(notebook_);
        wxBoxSizer* stepsSizer = new wxBoxSizer(wxVERTICAL);

        wxFlexGridSizer* grid = new wxFlexGridSizer(kMaxSteps + 1, 4, 6, 6);
        grid->AddGrowableCol(1, 1);
        grid->AddGrowableCol(2, 1);
        grid->AddGrowableCol(3, 1);

        grid->Add(new wxStaticText(stepsPage_, wxID_ANY, "№"), 0, wxALIGN_CENTER);
        grid->Add(new wxStaticText(stepsPage_, wxID_ANY, "Температура, °C"), 0, wxALIGN_CENTER);
        grid->Add(new wxStaticText(stepsPage_, wxID_ANY, "Выход, мин"), 0, wxALIGN_CENTER);
        grid->Add(new wxStaticText(stepsPage_, wxID_ANY, "Выдержка, мин"), 0, wxALIGN_CENTER);

        for (int i = 0; i < kMaxSteps; ++i) {
            grid->Add(new wxStaticText(stepsPage_, wxID_ANY,
                          wxString::Format("%d", i + 1)),
                      0, wxALIGN_CENTER_VERTICAL);
            tempCtrl_[i] = new wxSpinCtrl(stepsPage_, wxID_ANY, wxEmptyString,
                                          wxDefaultPosition, wxDefaultSize,
                                          wxSP_ARROW_KEYS, 0, 1260, 0);
            tempCtrl_[i]->SetToolTip("Целевая температура шага, °C. 0 = шаг не используется.");

            rateCtrl_[i] = new wxSpinCtrl(stepsPage_, wxID_ANY, wxEmptyString,
                                          wxDefaultPosition, wxDefaultSize,
                                          wxSP_ARROW_KEYS, 0, 1092, 0);
            rateCtrl_[i]->SetToolTip("Время выхода на температуру, мин. Рассчитывается по толщине при загрузке из справочника.");

            holdCtrl_[i] = new wxSpinCtrl(stepsPage_, wxID_ANY, wxEmptyString,
                                          wxDefaultPosition, wxDefaultSize,
                                          wxSP_ARROW_KEYS, 0, 1092, 0);
            holdCtrl_[i]->SetToolTip("Время выдержки при температуре, мин. Рассчитывается по толщине при загрузке из справочника.");

            grid->Add(tempCtrl_[i], 1, wxEXPAND);
            grid->Add(rateCtrl_[i], 1, wxEXPAND);
            grid->Add(holdCtrl_[i], 1, wxEXPAND);
        }

        stepsSizer->Add(grid, 1, wxEXPAND | wxALL, 6);

        wxBoxSizer* loadRow = new wxBoxSizer(wxHORIZONTAL);
        btnLoadFromDefaults_ = new wxButton(stepsPage_, wxID_ANY,
            "Загрузить из справочника (материал + режим)");
        btnLoadFromDefaults_->SetToolTip(
            "Открывает список шаблонов для выбранных материала и режима. "
            "Времена шагов рассчитываются по толщине детали.");
        loadRow->Add(btnLoadFromDefaults_, 0, wxRIGHT, 6);

        // Шаги можно взять не только из справочника, но и из прибора
        if (devices_ && !furnaces_.empty()) {
            btnFromFurnace_ = new wxButton(stepsPage_, wxID_ANY, "Из устройства...");
            btnFromFurnace_->SetToolTip(
                "Прочитать шаги из программы прибора и заполнить ими таблицу. "
                "Материал, режим и среда не меняются.");
            loadRow->Add(btnFromFurnace_, 0);
            Bind(wxEVT_BUTTON, &EditPartDialog::onFromFurnace, this,
                 btnFromFurnace_->GetId());
        }

        loadRow->AddStretchSpacer();
        stepsSizer->Add(loadRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        stepsPage_->SetSizer(stepsSizer);
        notebook_->AddPage(stepsPage_, "Шаги");

        // Страница «Точки» создаётся всегда, но попадает в закладки только
        // если у выбранного режима extra_tab == 1 (см. updatePointsTab).
        buildPointsPage();

        v->Add(notebook_, 1, wxEXPAND | wxLEFT | wxRIGHT, 12);

        // --- Загрузка в печь прямо из карточки ---
        // Строка есть всегда, но кнопка активна только для рецепта из списка
        // «Рецепты»: открытый из карты рецепт здесь только выбирают.
        wxBoxSizer* sendRow = new wxBoxSizer(wxHORIZONTAL);

        sendRow->Add(new wxStaticText(this, wxID_ANY, "Устройство:"),
                     0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
        furnaceChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& d : furnaces_)
            furnaceChoice_->Append(wxString::FromUTF8(d.name));
        const int furnacePick = pickFurnaceIndex(furnaces_, devices_);
        if (furnacePick >= 0) furnaceChoice_->SetSelection(furnacePick);
        sendRow->Add(furnaceChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

        sendRow->Add(new wxStaticText(this, wxID_ANY, "Программа ТРМ251:"),
                     0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
        slotChoice_ = new wxChoice(this, wxID_ANY);
        for (int i = 1; i <= 3; ++i)
            slotChoice_->Append(wxString::Format("%d", i));
        slotChoice_->SetSelection(0);
        sendRow->Add(slotChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

        sendRow->AddStretchSpacer();

        btnSend_ = new wxButton(this, wxID_ANY, "Загрузить рецепт");
        sendRow->Add(btnSend_, 0);

        v->Add(sendRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

        v->Add(CreateButtonSizer(wxOK | wxCANCEL), 0,
               wxEXPAND | wxALL, 8);
        SetSizer(v);

        Bind(wxEVT_BUTTON, &EditPartDialog::onOk,               this, wxID_OK);
        Bind(wxEVT_BUTTON, &EditPartDialog::onSendToFurnace,     this, btnSend_->GetId());
        Bind(wxEVT_BUTTON, &EditPartDialog::onLoadFromDefaults, this,
             btnLoadFromDefaults_->GetId());
        Bind(wxEVT_CHOICE, &EditPartDialog::onMaterialOrModeChanged, this,
             materialChoice_->GetId());
        Bind(wxEVT_CHOICE, &EditPartDialog::onMaterialOrModeChanged, this,
             modeChoice_->GetId());
        nameCtrl_->SetFocus();

        refreshSendState();
    }

    // ---------------- страница «Точки» ----------------
    void buildPointsPage() {
        pointsPage_ = new wxPanel(notebook_);
        wxBoxSizer* ps = new wxBoxSizer(wxVERTICAL);

        curvePanel_ = new CurvePanel(pointsPage_);

        wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(new wxStaticText(pointsPage_, wxID_ANY, "Целевая твёрдость, HRC:"),
                 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

        targetHrcCtrl_ = new wxSpinCtrl(pointsPage_, wxID_ANY, wxEmptyString,
                                        wxDefaultPosition, wxDefaultSize,
                                        wxSP_ARROW_KEYS, 0, 70, 0);
        targetHrcCtrl_->SetToolTip("Твёрдость, которую нужно получить отпуском. "
                                   "По ней рассчитывается температура.");
        row->Add(targetHrcCtrl_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

        btnCalc_ = new wxButton(pointsPage_, wxID_ANY, "Рассчитать температуру");
        row->Add(btnCalc_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

        btnApplyTemp_ = new wxButton(pointsPage_, wxID_ANY, "Вставить в шаг");
        btnApplyTemp_->Enable(false);
        btnApplyTemp_->SetToolTip("Записать расчётную температуру в ближайший шаг. "
                                  "Если для температуры есть предупреждение, "
                                  "его текст будет добавлен в конец примечания рецепта.");
        row->Add(btnApplyTemp_, 0, wxALIGN_CENTER_VERTICAL);

        ps->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT, 6);

        calcResult_ = new wxStaticText(pointsPage_, wxID_ANY, "");
        ps->Add(calcResult_, 0, wxLEFT | wxRIGHT | wxTOP, 8);

        // График и прокручиваемое поле предупреждения — рядом по горизонтали.
        // Так оба видны при штатной высоте окна 720 px и даже у уже сохранённых
        // окон меньшего размера (минимальная высота поднята до 720).
        wxBoxSizer* plotRow = new wxBoxSizer(wxHORIZONTAL);
        plotRow->Add(curvePanel_, 1, wxEXPAND | wxALL, 6);

        wxStaticBoxSizer* warnBox = new wxStaticBoxSizer(
            wxVERTICAL, pointsPage_, "Предупреждение оператору");
        warnText_ = new wxTextCtrl(warnBox->GetStaticBox(), wxID_ANY, "",
                                   wxDefaultPosition, wxSize(300, 96),
                                   wxTE_MULTILINE | wxTE_READONLY |
                                   wxTE_WORDWRAP | wxVSCROLL);
        warnText_->SetBackgroundColour(wxColour(255, 249, 235));
        warnText_->SetToolTip("Текст предупреждения для рассчитанной температуры. "
                              "Поле можно прокручивать; кнопка «Вставить в шаг» "
                              "добавит этот текст в примечание рецепта.");
        warnBox->Add(warnText_, 1, wxEXPAND | wxALL, 4);
        plotRow->Add(warnBox, 0, wxEXPAND | wxALL, 6);
        ps->Add(plotRow, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 4);
        resetWarningPreview();
        curvePanel_->setPickHandler([this](int hrc) {
            targetHrcCtrl_->SetValue(hrc);
            calculateTemperature();
        });

        pointsPage_->SetSizer(ps);

        // Пока страница не добавлена в закладки, она должна быть скрыта:
        // иначе, будучи дочерним окном notebook, она рисуется поверх заголовков.
        pointsPage_->Hide();

        pointsPage_->Bind(wxEVT_BUTTON, &EditPartDialog::onCalc,      this, btnCalc_->GetId());
        pointsPage_->Bind(wxEVT_BUTTON, &EditPartDialog::onApplyTemp, this, btnApplyTemp_->GetId());
    }

    int currentModeId() const {
        const int sel = modeChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(modes_.size())) return 0;
        return modes_[sel].id;
    }

    int currentMaterialId() const {
        const int sel = materialChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(materials_.size())) return 0;
        return materials_[sel].id;
    }

    void onMaterialOrModeChanged(wxCommandEvent&) {
        updatePointsTab();
    }

    // Закладка «Точки» показывается только для режимов с extra_tab == 1
    void updatePointsTab() {
        const int modeId = currentModeId();
        bool needPoints = false;
        for (const auto& m : modes_)
            if (m.id == modeId) { needPoints = (m.extra_tab == 1); break; }

        const int page = notebook_->FindPage(pointsPage_);
        if (needPoints && page == wxNOT_FOUND) {
            notebook_->AddPage(pointsPage_, "Точки");
            notebook_->Layout();
        } else if (!needPoints && page != wxNOT_FOUND) {
            notebook_->RemovePage(page);
            notebook_->Layout();
        }

        if (needPoints) reloadPoints();
    }

    void reloadPoints() {
        points_.clear();
        zones_.clear();
        calcTemp_ = 0;

        if (curves_ && currentMaterialId() > 0) {
            // Кривая отпуска для марки — общая. Низкий/средний/высокий отпуск
            // в справочнике задают лишь участки одной зависимости; график и
            // расчёт должны видеть весь диапазон, а не обрываться на 450 °C
            // только потому, что в рецепте выбран «средний» отпуск.
            curves_->listByMaterialMode(currentMaterialId(), 0, points_);
        }
        if (exclusions_ && currentMaterialId() > 0) {
            exclusions_->listByMaterialAndMode(currentMaterialId(),
                                               currentModeId(), zones_);
        }

        curvePanel_->setData(points_, zones_);

        // цель по умолчанию: из карты, иначе середина диапазона точек
        if (presetHardness_ > 0)
            targetHrcCtrl_->SetValue(presetHardness_);
        else if (targetHrcCtrl_->GetValue() == 0 && !points_.empty()) {
            double sum = 0;
            for (const auto& p : points_) sum += p.hardness;
            targetHrcCtrl_->SetValue(static_cast<int>(sum / points_.size() + 0.5));
        }

        calcResult_->SetLabel(points_.empty()
            ? "Для этой марки нет справочных точек."
            : wxString::Format("Точек в справочнике: %d. Введите твёрдость и нажмите «Рассчитать».",
                               static_cast<int>(points_.size())));
        activeWarnings_.clear();
        resetWarningPreview();
        btnApplyTemp_->Enable(false);
    }

    void onCalc(wxCommandEvent&) {
        calculateTemperature();
    }

    void calculateTemperature() {
        const int target = targetHrcCtrl_->GetValue();
        calcTemp_ = 0;
        activeWarnings_.clear();
        warnText_->SetForegroundColour(wxColour(70, 70, 70));
        warnText_->SetValue("Температура не рассчитана — предупреждения не подбирались.");

        int temp = 0;
        if (!CurveRepository::tempForHardness(points_, target, temp)) {
            calcResult_->SetLabel(wxString::Format(
                "Твёрдость %d HRC вне диапазона справочных точек — рассчитать нельзя.", target));
            curvePanel_->clearSelection();
            btnApplyTemp_->Enable(false);
            return;
        }

        calcTemp_ = temp;
        calcResult_->SetLabel(wxString::Format(
            "Для твёрдости %d HRC температура отпуска около %d °C.", target, temp));
        curvePanel_->setSelection(target, temp);
        btnApplyTemp_->Enable(true);

        // Подходят все зоны, накрывающие температуру (границы включительно).
        // У каждой свой вид и текст; неподходящие диапазоны не показываем.
        activeWarnings_ = exclusion_warnings::formatForTemperature(zones_, temp);
        if (!activeWarnings_.IsEmpty()) {
            warnText_->SetForegroundColour(wxColour(170, 0, 0));
            warnText_->SetValue("Внимание!\n" + activeWarnings_);
        } else {
            warnText_->SetForegroundColour(wxColour(70, 70, 70));
            warnText_->SetValue("Для рассчитанной температуры предупреждений нет.");
        }
        warnText_->SetInsertionPoint(0);
    }

    void onApplyTemp(wxCommandEvent&) {
        if (calcTemp_ <= 0) return;

        // Пишем в ближайший по температуре шаг: для отпуска это обычно шаг 1
        int best = 0;
        int bestDiff = -1;
        for (int i = 0; i < kMaxSteps; ++i) {
            const int t = tempCtrl_[i]->GetValue();
            if (t <= 0) continue;
            const int diff = std::abs(t - calcTemp_);
            if (bestDiff < 0 || diff < bestDiff) { bestDiff = diff; best = i; }
        }
        tempCtrl_[best]->SetValue(calcTemp_);

        wxString result = wxString::Format(
            "Температура %d °C записана в шаг %d.", calcTemp_, best + 1);
        if (!activeWarnings_.IsEmpty()) {
            const exclusion_warnings::NoteAppendResult appended =
                exclusion_warnings::appendToNote(notesField_->note(),
                                                 activeWarnings_);
            if (appended.added) {
                notesField_->setNote(appended.notes);
                result += " Предупреждение добавлено в примечание рецепта.";
            } else {
                result += " Такое предупреждение уже есть в примечании.";
            }
        }
        calcResult_->SetLabel(result);
    }

    void resetWarningPreview() {
        if (!warnText_) return;
        warnText_->SetForegroundColour(wxColour(90, 90, 90));
        warnText_->SetValue("Здесь появится предупреждение после расчёта температуры.");
        warnText_->SetInsertionPoint(0);
    }

    void fillFromPart(const Part& p) {
        nameCtrl_->SetValue(wxString::FromUTF8(p.name));
        notesField_->setNote(wxString::FromUTF8(p.notes));
        thicknessCtrl_->SetValue(p.thickness);

        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == p.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < modes_.size(); ++i)
            if (modes_[i].id == p.mode_id) {
                modeChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < cooling_.size(); ++i)
            if (cooling_[i].id == p.cooling_id) {
                coolingChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        for (int i = 0; i < kMaxSteps; ++i) {
            tempCtrl_[i]->SetValue(0);
            rateCtrl_[i]->SetValue(0);
            holdCtrl_[i]->SetValue(0);
        }
        for (const auto& s : p.steps) {
            if (s.number >= 1 && s.number <= kMaxSteps) {
                int i = s.number - 1;
                tempCtrl_[i]->SetValue(s.temp);
                rateCtrl_[i]->SetValue(s.rate_min);
                holdCtrl_[i]->SetValue(s.hold_min);
            }
        }
    }

    void selectMaterialById(int id) {
        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                return;
            }
    }

    void selectModeById(int id) {
        for (size_t i = 0; i < modes_.size(); ++i)
            if (modes_[i].id == id) {
                modeChoice_->SetSelection(static_cast<int>(i));
                return;
            }
    }

    void onLoadFromDefaults(wxCommandEvent&) {
        int currentMatId = 0, currentModeId = 0;
        int matSel = materialChoice_->GetSelection();
        if (matSel != wxNOT_FOUND && matSel < static_cast<int>(materials_.size()))
            currentMatId = materials_[matSel].id;
        int modeSel = modeChoice_->GetSelection();
        if (modeSel != wxNOT_FOUND && modeSel < static_cast<int>(modes_.size()))
            currentModeId = modes_[modeSel].id;

        SelectDefaultDialog dlg(this, defaults_, materials_, modes_,
                                currentMatId, currentModeId);
        if (dlg.ShowModal() != wxID_OK) return;

        const Default& d = dlg.selectedDefault();

        for (size_t i = 0; i < materials_.size(); ++i)
            if (materials_[i].id == d.material_id) {
                materialChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < modes_.size(); ++i)
            if (modes_[i].id == d.mode_id) {
                modeChoice_->SetSelection(static_cast<int>(i));
                break;
            }
        for (size_t i = 0; i < cooling_.size(); ++i)
            if (cooling_[i].id == d.cooling_id) {
                coolingChoice_->SetSelection(static_cast<int>(i));
                break;
            }

        double thickness = thicknessCtrl_->GetValue();

        for (int i = 0; i < kMaxSteps; ++i) {
            tempCtrl_[i]->SetValue(0);
            rateCtrl_[i]->SetValue(0);
            holdCtrl_[i]->SetValue(0);
        }

        int idx = 0;
        for (const auto& s : d.steps) {
            if (idx >= kMaxSteps) break;
            int rate = calcStepTime(s.min_rate, s.coeff_rate, thickness);
            int hold = calcStepTime(s.min_hold, s.coeff_hold, thickness);
            tempCtrl_[idx]->SetValue(s.temp);
            rateCtrl_[idx]->SetValue(rate);
            holdCtrl_[idx]->SetValue(hold);
            ++idx;
        }

        // Описание из справочного режима копируем в примечание рецепта
        wxString defNotes = wxString::FromUTF8(d.notes);
        wxString defNotesTrim = defNotes;
        defNotesTrim.Trim().Trim(false);

        bool notesCopied = false;
        if (!defNotesTrim.IsEmpty()) {
            wxString current = notesField_->note();
            wxString currentTrim = current;
            currentTrim.Trim().Trim(false);

            if (currentTrim.IsEmpty()) {
                notesField_->setNote(defNotes);
                notesCopied = true;
            } else if (current != defNotes) {
                int answer = wxMessageBox(
                    "В поле «Примечание» уже есть текст.\n"
                    "Заменить его описанием из справочного режима?",
                    "Загрузка из справочника",
                    wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
                if (answer == wxYES) {
                    notesField_->setNote(defNotes);
                    notesCopied = true;
                }
            }
        }

        wxString msg = wxString::Format(
            "Загружено шагов: %d из шаблона \"%s\".\n",
            static_cast<int>(d.steps.size()),
            wxString::FromUTF8(d.name));

        if (thickness <= 0.0) {
            msg += "\nТолщина не указана - использованы минимальные времена.";
        } else {
            msg += wxString::Format("\nРасчёт по толщине %.1f мм.", thickness);
        }
        if (notesCopied)
            msg += "\nОписание скопировано в примечание.";

        wxMessageBox(msg, "Загрузка из справочника", wxOK | wxICON_INFORMATION, this);
    }

    void onFromFurnace(wxCommandEvent&) {
        if (!devices_ || furnaces_.empty()) return;

        StepsFromFurnaceDialog dlg(this, devices_, furnaces_);
        if (dlg.ShowModal() != wxID_OK) return;

        const std::vector<Step> steps = dlg.steps();
        if (steps.empty()) return;

        bool hasAny = false;
        for (int i = 0; i < kMaxSteps; ++i)
            if (tempCtrl_[i]->GetValue() > 0) hasAny = true;

        if (hasAny) {
            const int answer = wxMessageBox(
                "В таблице шагов уже есть значения. Заменить их шагами из устройства?",
                "Шаги из устройства", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
            if (answer != wxYES) return;
        }

        for (int i = 0; i < kMaxSteps; ++i) {
            const Step* found = nullptr;
            for (const auto& s : steps)
                if (s.number == i + 1) { found = &s; break; }

            tempCtrl_[i]->SetValue(found ? found->temp : 0);
            rateCtrl_[i]->SetValue(found ? found->rate_min : 0);
            holdCtrl_[i]->SetValue(found ? found->hold_min : 0);
        }

        Logger::info(wxString::Format(
            "Шаги взяты из устройства %d, программа %d",
            dlg.deviceId(), dlg.selectedSlot()).ToStdString());
    }

    bool collectToPart() {
        wxString name = nameCtrl_->GetValue().Trim().Trim(false);
        if (name.IsEmpty()) {
            wxMessageBox("Название не может быть пустым.", "Ошибка", wxOK | wxICON_WARNING, this);
            nameCtrl_->SetFocus();
            return false;
        }
        if (materialChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите материал.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        if (modeChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите режим.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        if (coolingChoice_->GetSelection() == wxNOT_FOUND) {
            wxMessageBox("Выберите среду охлаждения.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }

        p_.name = name.utf8_string();

        int mi = materialChoice_->GetSelection();
        p_.material_id   = materials_[mi].id;
        p_.material_name = materials_[mi].name;

        int moi = modeChoice_->GetSelection();
        p_.mode_id   = modes_[moi].id;
        p_.mode_name = modes_[moi].name;

        int ci = coolingChoice_->GetSelection();
        p_.cooling_id   = cooling_[ci].id;
        p_.cooling_name = cooling_[ci].name;

        p_.thickness = thicknessCtrl_->GetValue();
        p_.notes     = notesField_->note().utf8_string();

        p_.steps.clear();
        int next_number = 1;
        for (int i = 0; i < kMaxSteps; ++i) {
            int temp = tempCtrl_[i]->GetValue();
            if (temp <= 0) continue;
            Step s;
            s.number   = next_number++;
            s.temp     = temp;
            s.rate_min = rateCtrl_[i]->GetValue();
            s.hold_min = holdCtrl_[i]->GetValue();
            p_.steps.push_back(s);
        }
        if (p_.steps.empty()) {
            wxMessageBox("Нужен хотя бы один шаг: укажите температуру > 0.", "Ошибка", wxOK | wxICON_WARNING, this);
            return false;
        }
        return true;
    }

    void onOk(wxCommandEvent&) {
        if (!collectToPart()) return;
        EndModal(wxID_OK);
    }

    // Кнопка «Загрузить в печь» активна только там, где это уместно:
    // рецепт из списка «Рецепты» уже сохранён и карточка не открыта из карты.
    void refreshSendState() {
        const bool canLoad = allowLoad_ && !isNew_
                             && devices_ != nullptr && !furnaces_.empty();
        btnSend_->Enable(canLoad);

        if (!allowLoad_) {
            btnSend_->SetToolTip(
                "Карточка открыта из карты: в этом контексте рецепт только выбирают "
                "для операции, поэтому загрузить его в устройство отсюда нельзя.");
        } else if (isNew_) {
            btnSend_->SetToolTip(
                "Сначала сохраните рецепт: загрузка в устройство доступна для рецепта, "
                "который уже есть в списке.");
        } else if (devices_ == nullptr || furnaces_.empty()) {
            btnSend_->SetToolTip(
                "Нет включённых устройств. Включите устройство в меню Настройки -> Устройства.");
        } else {
            btnSend_->SetToolTip(
                "Записать текущие шаги рецепта в выбранную программу прибора. "
                "Остальные программы этого устройства не изменяются.");
        }
    }

    void onSendToFurnace(wxCommandEvent&) {
        if (!allowLoad_ || isNew_ || !devices_ || furnaces_.empty()) return;

        const int sel = furnaceChoice_->GetSelection();
        if (sel == wxNOT_FOUND || sel >= static_cast<int>(furnaces_.size())) {
            wxMessageBox("Выберите устройство.", "Загрузка рецепта",
                         wxOK | wxICON_INFORMATION, this);
            return;
        }
        const Device& dev = furnaces_[sel];
        const int slot = slotChoice_->GetSelection() + 1;

        // Отправляем то, что сейчас в форме: оператор может править рецепт
        // и загрузить его, не сохраняя (сохранение — отдельное действие).
        if (!collectToPart()) return;

        const DeviceState st = devices_->getState(dev.id);
        if (!st.connected) {
            wxMessageBox(wxString::Format("Нет связи с устройством \"%s\".\n%s",
                             wxString::FromUTF8(dev.name),
                             wxString::FromUTF8(st.error)),
                         "Загрузка рецепта", wxOK | wxICON_ERROR, this);
            return;
        }
        // «Стоп» (0) и «Завершено» (3) — оба годятся: из завершения
        // прибор снимается сам перед записью.
        if (st.mode != 0 && st.mode != 3) {
            wxMessageBox(wxString::Format("Прибор не в режиме «Стоп» (режим %d).\n"
                                          "Остановите программу и повторите загрузку.",
                                          st.mode),
                         "Загрузка рецепта", wxOK | wxICON_WARNING, this);
            return;
        }

        const int answer = wxMessageBox(
            wxString::Format("Загрузить рецепт \"%s\" в устройство \"%s\", программа %d?\n\n"
                             "Будут записаны текущие значения карточки: шагов %d.\n"
                             "Остальные программы прибора не изменяются.",
                             wxString::FromUTF8(p_.name), wxString::FromUTF8(dev.name),
                             slot, static_cast<int>(p_.steps.size())),
            "Загрузка рецепта", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
        if (answer != wxYES) return;

        DeviceCommand cmd;
        cmd.type  = CommandType::LoadProgram;
        cmd.slot  = slot;
        cmd.t_scl = 0;
        cmd.steps = p_.steps;

        Logger::info(wxString::Format(
            "Отправка LoadProgram в устройство %d: рецепт '%s', слот %d, шагов %d (карточка рецепта)",
            dev.id, wxString::FromUTF8(p_.name), slot,
            static_cast<int>(cmd.steps.size())));

        EventLog::write(EventType::ProgramLoaded,
            wxString::Format("Устройство %d, программа %d: '%s'",
                dev.id, slot, wxString::FromUTF8(p_.name)), dev.id);

        devices_->sendCommand(dev.id, cmd);

        wxMessageBox(wxString::Format(
                         "Команда поставлена в очередь для устройства \"%s\":\n"
                         "рецепт \"%s\" -> программа %d.\n\n"
                         "Результат записи появится в сообщениях по мере выполнения.",
                         wxString::FromUTF8(dev.name), wxString::FromUTF8(p_.name), slot),
                     "Загрузка рецепта", wxOK | wxICON_INFORMATION, this);
    }

    Part&                p_;
    bool                 isNew_ = false;
    bool                 allowLoad_ = true;
    DeviceManager*       devices_ = nullptr;
    std::vector<Device>  furnaces_;
    DefaultRepository&   defaults_;
    int                  presetMaterialId_;
    int                  presetModeId_;
    double               presetThickness_;
    int                  presetHardness_;
    CurveRepository*     curves_;
    ExclusionRepository* exclusions_;
    std::vector<Material> materials_;
    std::vector<Mode>     modes_;
    std::vector<Cooling>  cooling_;

    wxTextCtrl*       nameCtrl_;
    wxChoice*         materialChoice_;
    wxChoice*         modeChoice_;
    wxChoice*         coolingChoice_;
    wxSpinCtrlDouble* thicknessCtrl_;
    NotesField*       notesField_ = nullptr;

    wxSpinCtrl* tempCtrl_[kMaxSteps];
    wxSpinCtrl* rateCtrl_[kMaxSteps];
    wxSpinCtrl* holdCtrl_[kMaxSteps];

    wxButton* btnLoadFromDefaults_;
    wxButton* btnFromFurnace_ = nullptr;

    // Загрузка в печь из карточки
    wxChoice* furnaceChoice_ = nullptr;
    wxChoice* slotChoice_ = nullptr;
    wxButton* btnSend_ = nullptr;

    // Закладки «Шаги» / «Точки»
    wxNotebook*   notebook_ = nullptr;
    wxPanel*      stepsPage_ = nullptr;
    wxPanel*      pointsPage_ = nullptr;
    CurvePanel*   curvePanel_ = nullptr;
    wxSpinCtrl*   targetHrcCtrl_ = nullptr;
    wxButton*     btnCalc_ = nullptr;
    wxButton*     btnApplyTemp_ = nullptr;
    wxStaticText* calcResult_ = nullptr;
    wxTextCtrl*   warnText_ = nullptr;

    std::vector<CurvePoint> points_;
    std::vector<Exclusion>  zones_;
    wxString activeWarnings_;
    int calcTemp_ = 0;
};

} // namespace

// ============================================================
//  PartDialog
// ============================================================
PartDialog::PartDialog(wxWindow* parent,
                       PartRepository&     repo,
                       MaterialRepository& materials,
                       ModeRepository&     modes,
                       CoolingRepository&  cooling,
                       DefaultRepository&  defaults,
                       bool allowLoad,
                       int  presetSlot,
                       int  presetMaterialId,
                       int  presetModeId,
                       double presetThickness,
                       int  presetHardness,
                       int  presetPartId,
                       CurveRepository*     curves,
                       ExclusionRepository* exclusions,
                       DeviceManager*       devices,
                       const std::vector<Device>& furnaces,
                       bool exportMode)
    : wxDialog(parent, wxID_ANY,
               allowLoad ? "Загрузка рецепта" : "Выбор рецепта",
               wxDefaultPosition, wxSize(1080, 620),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , repo_(repo)
    , materials_(materials)
    , modes_(modes)
    , cooling_(cooling)
    , defaults_(defaults)
    , allowLoad_(allowLoad && !exportMode)
    , exportMode_(exportMode)
    , presetSlot_(presetSlot)
    , presetMaterialId_(presetMaterialId)
    , presetModeId_(presetModeId)
    , presetThickness_(presetThickness)
    , presetHardness_(presetHardness)
    , presetPartId_(presetPartId)
    , curves_(curves)
    , exclusions_(exclusions)
    , devices_(devices)
    , furnaces_(furnaces)
{
    materials.listVisible(visibleMaterials_);
    modes.listVisible(visibleModes_);

    createControls();

    // Предустановка фильтров
    for (size_t i = 0; i < visibleMaterials_.size(); ++i) {
        if (visibleMaterials_[i].id == presetMaterialId_) {
            materialFilter_->SetSelection(static_cast<int>(i) + 1);
            break;
        }
    }
    for (size_t i = 0; i < visibleModes_.size(); ++i) {
        if (visibleModes_[i].id == presetModeId_) {
            modeFilter_->SetSelection(static_cast<int>(i) + 1);
            break;
        }
    }

    reloadList();

    // Список открыли ради конкретного рецепта (клик по ячейке «Рецепт» в карте):
    // показываем и выделяем его. Если фильтры «Материал»/«Режим» его не
    // пропускают (у рецепта другой режим, чем у операции карты), сбрасываем
    // их на «Все» - иначе оператор опять его не найдёт.
    if (presetPartId_ > 0) {
        bool inList = false;
        for (const auto& p : filtered_)
            if (p.id == presetPartId_) { inList = true; break; }

        if (!inList) {
            if (materialFilter_->GetCount() > 0) materialFilter_->SetSelection(0);
            if (modeFilter_->GetCount() > 0)     modeFilter_->SetSelection(0);
            applyFilters();
            applySort();
            fillList();
        }
        selectById(presetPartId_, true);

        // В конструкторе диалог ещё не показан, а sizer не разложен: размер
        // списка нулевой, и прокрутка к строке может не сработать. Повторяем
        // выделение, когда окно уже на экране.
        CallAfter([this] {
            if (IsShown()) selectById(presetPartId_, true);
        });
    }

    WindowState::attach(this, "dlg.parts",
                        wxSize(1080, 620), wxSize(820, 460));
    HelpManager::bindF1(this, "recipes");
}

void PartDialog::createControls() {
    wxBoxSizer* v = new wxBoxSizer(wxVERTICAL);

    // --- Фильтры ---
    wxBoxSizer* filterRow = new wxBoxSizer(wxHORIZONTAL);
    filterRow->Add(new wxStaticText(this, wxID_ANY, "Имя:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    nameFilter_ = new wxTextCtrl(this, wxID_ANY);
    filterRow->Add(nameFilter_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Материал:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    materialFilter_ = new wxChoice(this, wxID_ANY);
    materialFilter_->Append("Все");
    for (const auto& m : visibleMaterials_)
        materialFilter_->Append(wxString::FromUTF8(m.name));
    materialFilter_->SetSelection(0);
    filterRow->Add(materialFilter_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);

    filterRow->Add(new wxStaticText(this, wxID_ANY, "Режим:"),
                   0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    modeFilter_ = new wxChoice(this, wxID_ANY);
    modeFilter_->Append("Все");
    for (const auto& m : visibleModes_)
        modeFilter_->Append(wxString::FromUTF8(m.name));
    modeFilter_->SetSelection(0);
    filterRow->Add(modeFilter_, 0, wxALIGN_CENTER_VERTICAL);

    v->Add(filterRow, 0, wxEXPAND | wxALL, 8);

    // --- Таблица ---
    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Название",   wxLIST_FORMAT_LEFT, 220);
    list_->AppendColumn("Материал",   wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Режим",      wxLIST_FORMAT_LEFT, 120);
    list_->AppendColumn("Среда",      wxLIST_FORMAT_LEFT, 100);
    list_->AppendColumn("Толщ.",      wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Шагов",      wxLIST_FORMAT_RIGHT, 60);
    list_->AppendColumn("Примечание", wxLIST_FORMAT_LEFT, 280);

    v->Add(list_, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    // --- Нижняя часть в две строки: сначала «куда грузить», потом кнопки ---
    // Иначе на узком окне (и при масштабе экрана 125-150%) ряд кнопок
    // не помещается и «Отмена» уезжает за край.
    if (allowLoad_) {
        wxBoxSizer* loadRow = new wxBoxSizer(wxHORIZONTAL);

        loadRow->Add(new wxStaticText(this, wxID_ANY, "Устройство:"),
                     0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

        furnaceChoice_ = new wxChoice(this, wxID_ANY);
        for (const auto& d : furnaces_)
            furnaceChoice_->Append(wxString::FromUTF8(d.name));
        const int furnacePick = pickFurnaceIndex(furnaces_, devices_);
        if (furnacePick >= 0) furnaceChoice_->SetSelection(furnacePick);
        furnaceChoice_->SetToolTip("В какое устройство загрузить рецепт. В списке только включённые устройства.");
        loadRow->Add(furnaceChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);

        if (presetSlot_ == 0) {
            loadRow->Add(new wxStaticText(this, wxID_ANY, "Программа ТРМ251:"),
                         0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

            slotChoice_ = new wxChoice(this, wxID_ANY);
            slotChoice_->Append("1");
            slotChoice_->Append("2");
            slotChoice_->Append("3");
            slotChoice_->SetSelection(0);
            slotChoice_->SetToolTip(
                "В какую программу прибора записать рецепт. Остальные программы "
                "не изменяются.");
            loadRow->Add(slotChoice_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);
        } else {
            slotChoice_ = nullptr;
            selectedSlot_ = presetSlot_ > 0 ? presetSlot_ : 1;
        }

        loadRow->AddStretchSpacer();

        // Главная кнопка — в той же строке, что выбор печи и программы
        btnLoad_ = new wxButton(this, wxID_OK, "Загрузить рецепт");
        btnLoad_->SetToolTip(
            "Записать выбранный рецепт в выбранную программу прибора. "
            "Остальные программы этого устройства не изменяются.");
        loadRow->Add(btnLoad_, 0, wxALIGN_CENTER_VERTICAL);

        v->Add(loadRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
    } else {
        furnaceChoice_ = nullptr;
        slotChoice_ = nullptr;
        selectedSlot_ = presetSlot_ > 0 ? presetSlot_ : 1;
        btnLoad_ = nullptr;
    }

    wxBoxSizer* h = new wxBoxSizer(wxHORIZONTAL);

    btnAdd_    = new wxButton(this, wxID_ANY, "Добавить");
    btnCopy_   = new wxButton(this, wxID_ANY, "Копировать");
    btnEdit_   = new wxButton(this, wxID_ANY, "Изменить");
    btnRemove_ = new wxButton(this, wxID_ANY, "Скрыть");
    btnRemove_->SetToolTip("Скрыть рецепт: он исчезнет из списков, но останется в базе, "
                           "поэтому карты, которые на него ссылаются, не сломаются.");

    h->Add(btnAdd_,    0, wxRIGHT, 6);
    h->Add(btnCopy_,   0, wxRIGHT, 6);
    h->Add(btnEdit_,   0, wxRIGHT, 6);
    h->Add(btnRemove_, 0, wxRIGHT, 20);

    if (!exportMode_) {
        btnPrint_ = new wxButton(this, wxID_ANY, "Печать...");
        btnPrint_->SetToolTip("Предпросмотр, печать и сохранение в PDF выбранного рецепта.");
        h->Add(btnPrint_, 0, wxRIGHT, 6);
    }

    h->AddStretchSpacer();

    // В режиме выбора (рецепт для операции карты) кнопка «Выбрать» остаётся
    // здесь: строки с выбором печи и программы в этом режиме нет.
    if (exportMode_) {
        btnAdd_->Hide();
        btnCopy_->Hide();
        btnEdit_->Hide();
        btnRemove_->Hide();

        btnExport_ = new wxButton(this, wxID_ANY, "Экспорт...");
        btnExport_->SetToolTip("Выгрузить в ZIP-архив рецепты, которые сейчас видны "
                               "в списке (с учётом фильтров), вместе с шагами.");
        h->Add(btnExport_, 0, wxRIGHT, 6);
    }

    // В режиме выбора (рецепт для операции карты) кнопка «Выбрать» остаётся
    // здесь: строки с выбором печи и программы в этом режиме нет.
    if (!allowLoad_ && !exportMode_) {
        btnLoad_ = new wxButton(this, wxID_OK, "Выбрать");
        h->Add(btnLoad_, 0, wxRIGHT, 6);
    }

    btnClose_ = new wxButton(this, wxID_CANCEL, exportMode_ ? "Закрыть" : "Отмена");
    h->Add(btnClose_, 0);

    v->Add(h, 0, wxEXPAND | wxALL, 8);
    SetSizer(v);

    Bind(wxEVT_BUTTON, &PartDialog::onAdd,     this, btnAdd_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onCopy,    this, btnCopy_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onEdit,    this, btnEdit_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onRemove,  this, btnRemove_->GetId());
    Bind(wxEVT_BUTTON, &PartDialog::onLoadClicked, this, wxID_OK);
    Bind(wxEVT_BUTTON, &PartDialog::onClose,   this, wxID_CANCEL);
    if (btnExport_)
        Bind(wxEVT_BUTTON, &PartDialog::onExport, this, btnExport_->GetId());
    if (btnPrint_)
        Bind(wxEVT_BUTTON, &PartDialog::onPrint, this, btnPrint_->GetId());
    Bind(wxEVT_TEXT,   &PartDialog::onFilterText,    this, nameFilter_->GetId());
    Bind(wxEVT_CHOICE, &PartDialog::onFilterChanged, this, materialFilter_->GetId());
    Bind(wxEVT_CHOICE, &PartDialog::onFilterChanged, this, modeFilter_->GetId());
    Bind(wxEVT_LIST_ITEM_SELECTED,   &PartDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_DESELECTED, &PartDialog::onSelectionChanged, this, list_->GetId());
    Bind(wxEVT_LIST_ITEM_ACTIVATED,  &PartDialog::onItemActivated,    this, list_->GetId());
    Bind(wxEVT_LIST_COL_CLICK,       &PartDialog::onColumnClick,      this, list_->GetId());

    updateButtons();
}

void PartDialog::reloadList() {
    if (!repo_.listAll(allParts_)) {
        wxMessageBox("Не удалось загрузить рецепты:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        allParts_.clear();
    }
    applyFilters();
    applySort();
    fillList();
    updateButtons();
}

void PartDialog::applyFilters() {
    filtered_.clear();

    wxString namePattern = nameFilter_->GetValue().Trim().Trim(false).Lower();
    int matSel = materialFilter_->GetSelection();
    int modSel = modeFilter_->GetSelection();
    int matId = (matSel > 0 && matSel <= static_cast<int>(visibleMaterials_.size()))
                ? visibleMaterials_[matSel - 1].id : 0;
    int modId = (modSel > 0 && modSel <= static_cast<int>(visibleModes_.size()))
                ? visibleModes_[modSel - 1].id : 0;

    for (const auto& p : allParts_) {
        if (matId > 0 && p.material_id != matId) continue;
        if (modId > 0 && p.mode_id != modId) continue;
        if (!namePattern.IsEmpty()) {
            wxString pn = wxString::FromUTF8(p.name).Lower();
            if (pn.Find(namePattern) == wxNOT_FOUND) continue;
        }
        filtered_.push_back(p);
    }
}

void PartDialog::applySort() {
    std::sort(filtered_.begin(), filtered_.end(), [this](const Part& a, const Part& b) {
        int cmp = 0;
        switch (sortColumn_) {
        case 0: cmp = a.name.compare(b.name); break;
        case 1: cmp = a.material_name.compare(b.material_name); break;
        case 2: cmp = a.mode_name.compare(b.mode_name); break;
        case 3: cmp = a.cooling_name.compare(b.cooling_name); break;
        case 4: cmp = (a.thickness < b.thickness) ? -1 : (a.thickness > b.thickness ? 1 : 0); break;
        case 5: cmp = (a.steps.size() < b.steps.size()) ? -1 : (a.steps.size() > b.steps.size() ? 1 : 0); break;
        case 6: cmp = a.notes.compare(b.notes); break;
        default: cmp = 0; break;
        }
        return sortAsc_ ? (cmp < 0) : (cmp > 0);
    });
}

void PartDialog::fillList() {
    list_->DeleteAllItems();

    long row = 0;
    for (const auto& p : filtered_) {
        long id = list_->InsertItem(row, wxString::FromUTF8(p.name));
        list_->SetItem(id, 1, wxString::FromUTF8(p.material_name));
        list_->SetItem(id, 2, wxString::FromUTF8(p.mode_name));
        list_->SetItem(id, 3, wxString::FromUTF8(p.cooling_name));
        list_->SetItem(id, 4, p.thickness > 0.0
                              ? wxString::Format("%.1f", p.thickness) : wxString("-"));
        list_->SetItem(id, 5, wxString::Format("%d", static_cast<int>(p.steps.size())));
        wxString notes = wxString::FromUTF8(p.notes);
        list_->SetItem(id, 6, notes.length() > 50 ? notes.Left(50) + "..." : notes);
        ++row;
    }
}

void PartDialog::updateButtons() {
    Part* p = selectedPartPtr();
    btnEdit_->Enable(p != nullptr);
    btnRemove_->Enable(p != nullptr);
    btnCopy_->Enable(p != nullptr);
    if (btnLoad_) btnLoad_->Enable(p != nullptr);
    if (btnExport_) btnExport_->Enable(!filtered_.empty());
    if (btnPrint_) btnPrint_->Enable(p != nullptr);
}

Part* PartDialog::selectedPartPtr() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return nullptr;
    return &filtered_[sel];
}

int PartDialog::selectedId() {
    long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= filtered_.size()) return 0;
    return filtered_[sel].id;
}

// Выделить рецепт по id после перезагрузки списка и прокрутить к нему.
// Строки в list_ идут в том же порядке, что и filtered_, поэтому номер
// строки - это индекс в filtered_.
void PartDialog::selectById(int id, bool focus) {
    long row = -1;
    if (id > 0) {
        for (size_t i = 0; i < filtered_.size(); ++i) {
            if (filtered_[i].id == id) { row = static_cast<long>(i); break; }
        }
    }

    // Старое выделение снимаем: строки могли сдвинуться или исчезнуть
    const long old = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (old >= 0 && old != row)
        list_->SetItemState(old, 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);

    if (row >= 0) {
        list_->SetItemState(row, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                            wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
        // EnsureVisible не двигает список, если строка уже видна:
        // откуда ушли - туда и вернулись.
        list_->EnsureVisible(row);
    }

    updateButtons();
    if (focus) list_->SetFocus();
}

void PartDialog::onFilterText(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilters();
    applySort();
    fillList();
    // Фокус оставляем в поле фильтра: оператор продолжает печатать
    selectById(keepId, false);
}

void PartDialog::onFilterChanged(wxCommandEvent&) {
    const int keepId = selectedId();
    applyFilters();
    applySort();
    fillList();
    selectById(keepId, false);
}

void PartDialog::onColumnClick(wxListEvent& event) {
    const int keepId = selectedId();
    int col = event.GetColumn();
    if (col == sortColumn_) sortAsc_ = !sortAsc_;
    else { sortColumn_ = col; sortAsc_ = true; }
    applySort();
    fillList();
    selectById(keepId, false);
}

void PartDialog::onSelectionChanged(wxListEvent&) {
    updateButtons();
}

void PartDialog::onItemActivated(wxListEvent&) {
    wxCommandEvent dummy;
    if (allowLoad_) onLoadClicked(dummy);
    else onEdit(dummy);
}

void PartDialog::onLoadClicked(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) {
        wxMessageBox("Выберите рецепт.", "Выбор рецепта", wxOK | wxICON_WARNING, this);
        return;
    }
    if (p->steps.empty()) {
        wxMessageBox("У выбранного рецепта нет шагов.", "Выбор рецепта", wxOK | wxICON_WARNING, this);
        return;
    }
    selectedPart_ = *p;
    if (slotChoice_) selectedSlot_ = slotChoice_->GetSelection() + 1;

    selectedDeviceId_ = 0;
    if (furnaceChoice_) {
        const int sel = furnaceChoice_->GetSelection();
        if (sel != wxNOT_FOUND && sel < static_cast<int>(furnaces_.size()))
            selectedDeviceId_ = furnaces_[sel].id;
    }

    if (allowLoad_ && selectedDeviceId_ == 0) {
        wxMessageBox("Не выбрано устройство. Включите устройство в меню Настройки -> Устройства.",
                     "Загрузка рецепта", wxOK | wxICON_WARNING, this);
        return;
    }

    EndModal(wxID_OK);
}

void PartDialog::onExport(wxCommandEvent&) {
    if (filtered_.empty()) {
        wxMessageBox("Фильтр не выбрал ни одного рецепта — выгружать нечего.",
                     "Экспорт рецептов", wxOK | wxICON_INFORMATION, this);
        return;
    }

    const wxString defName = wxString::Format("Рецепты_%s.zip",
        wxDateTime::Now().Format("%Y-%m-%d"));
    wxFileDialog dlg(this, "Экспорт рецептов", wxEmptyString, defName,
                     "Архив рецептов (*.zip)|*.zip",
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;

    wxString path = dlg.GetPath();
    if (!path.Lower().EndsWith(".zip")) path += ".zip";

    wxBusyCursor busy;
    RecipeExporter exporter;
    RecipeExportReport rep;
    if (!exporter.run(path.utf8_string(), filtered_, rep)) {
        wxMessageBox("Не удалось сохранить архив:\n" +
                         wxString::FromUTF8(exporter.lastError()),
                     "Экспорт рецептов", wxOK | wxICON_ERROR, this);
        return;
    }

    wxMessageBox(wxString::Format(
        "Выгружено рецептов: %d\nШагов: %d\n\nФайл:\n%s",
        rep.recipes, rep.steps, path),
        "Экспорт рецептов", wxOK | wxICON_INFORMATION, this);

    EventLog::write(EventType::ExportRecipes,
        wxString::Format("Экспорт рецептов: %s (%d рецептов, %d шагов)",
                         path, rep.recipes, rep.steps));
    Logger::info(wxString::Format(
        "Экспорт рецептов: %s, рецептов %d, шагов %d",
        path, rep.recipes, rep.steps).ToStdString());
}

void PartDialog::onPrint(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) {
        wxMessageBox("Выберите рецепт.", "Печать рецепта",
                     wxOK | wxICON_WARNING, this);
        return;
    }
    PrintForms::Document doc = PrintForms::buildRecipe(*p, &materials_);
    showPrintPreview(this, doc);
}

void PartDialog::onNotesDblClick(wxListEvent&) {
    // (не используется, двойной клик = выбрать/изменить)
}

void PartDialog::onAdd(wxCommandEvent&) {
    Part p;
    // Материал и режим подставляем те, ради которых открыли список
    EditPartDialog dlg(this, p, true, materials_, modes_, cooling_, defaults_,
                       false, presetMaterialId_, presetModeId_, presetThickness_,
                       presetHardness_, curves_, exclusions_,
                       allowLoad_, devices_, furnaces_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(p)) {
        wxMessageBox("Не удалось добавить рецепт:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartCreated,
        wxString::Format("ID %d '%s', шаги: %s",
            p.id, wxString::FromUTF8(p.name.c_str()),
            EventLog::stepsToString(p.steps)));
    reloadList();

    // Выделяем только что созданный рецепт, чтобы его сразу можно было выбрать
    selectById(p.id, true);
}

void PartDialog::onCopy(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) return;
    Part copy = *p;
    copy.id = 0;
    // Суффикс берём через wxString: строки в exe — CP1251, а name хранится в UTF-8
    copy.name += wxString("_копия").utf8_string();
    copy.created_at.clear();
    copy.updated_at.clear();

    EditPartDialog dlg(this, copy, true, materials_, modes_, cooling_, defaults_, true, 0, 0, 0.0, presetHardness_, curves_, exclusions_, allowLoad_, devices_, furnaces_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (!repo_.insert(copy)) {
        wxMessageBox("Не удалось создать копию:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartCopied,
        wxString::Format("ID %d '%s', оригинал ID %d '%s'",
            copy.id, wxString::FromUTF8(copy.name.c_str()),
            p->id, wxString::FromUTF8(p->name.c_str())));
    reloadList();
    // Выделяем копию: обычно её и правят следом
    selectById(copy.id, true);
}

void PartDialog::onEdit(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) return;
    const int keepId = p->id;   // id при правке не меняется: по нему и вернёмся
    Part copy = *p;
    EditPartDialog dlg(this, copy, false, materials_, modes_, cooling_, defaults_, false, 0, 0, 0.0, presetHardness_, curves_, exclusions_, allowLoad_, devices_, furnaces_);
    if (dlg.ShowModal() != wxID_OK) {
        // Отмена: запись та же, список не перезагружали - вернуть только фокус
        selectById(keepId, true);
        return;
    }
    if (!repo_.update(copy)) {
        wxMessageBox("Не удалось сохранить изменения:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    wxString ch;
    EventLog::diff("Название",  p->name,          copy.name,          ch);
    EventLog::diff("Материал",  p->material_name, copy.material_name, ch);
    EventLog::diff("Режим",     p->mode_name,     copy.mode_name,     ch);
    EventLog::diff("Среда",     p->cooling_name,  copy.cooling_name,  ch);
    EventLog::diff("Толщина",   p->thickness,     copy.thickness,     ch);
    EventLog::diffSteps(p->steps, copy.steps, ch);
    if (!ch.IsEmpty())
        EventLog::write(EventType::PartUpdated,
            wxString::Format("ID %d '%s': %s", p->id, wxString::FromUTF8(p->name.c_str()), ch));
    reloadList();
    // Возвращаемся на ту же строку: рецепт мог переименоваться, id тот же
    selectById(keepId, true);
}

void PartDialog::onRemove(wxCommandEvent&) {
    Part* p = selectedPartPtr();
    if (!p) return;

    // Соседняя строка: её выделим после скрытия (следующую, а если скрыли
    // последнюю - предыдущую), чтобы не потерять место в списке.
    const long sel = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    int neighborId = 0;
    if (sel >= 0) {
        if (sel + 1 < static_cast<long>(filtered_.size()))
            neighborId = filtered_[sel + 1].id;
        else if (sel > 0)
            neighborId = filtered_[sel - 1].id;
    }

    int answer = wxMessageBox(
        wxString::Format("Скрыть рецепт \"%s\"?\n\n"
                         "Рецепт исчезнет из списков, но останется в базе, "
                         "поэтому карты, которые на него ссылаются, продолжат работать.",
                         wxString::FromUTF8(p->name)),
        "Скрытие рецепта", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this);
    if (answer != wxYES) return;
    if (!repo_.hide(p->id)) {
        wxMessageBox("Не удалось скрыть:\n" + wxString::FromUTF8(repo_.lastError()),
                     "Ошибка", wxOK | wxICON_ERROR, this);
        return;
    }
    EventLog::write(EventType::PartHidden,
        wxString::Format("ID %d '%s'", p->id, wxString::FromUTF8(p->name.c_str())));
    reloadList();
    selectById(neighborId, true);
}

void PartDialog::onClose(wxCommandEvent&) {
    EndModal(wxID_CANCEL);
}
