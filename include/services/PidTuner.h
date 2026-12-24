#pragma once
#include <vector>

// ============================================================
//  Подбор ПИД по автоколебаниям (relay feedback).
//
//  Модуль не зависит от wxWidgets и БД: только чистая логика
//  обработки выборки «время — температура — выход». Это позволяет
//  проверять алгоритм отдельным тестом (scratch/test_pid_tuner.cpp).
//
//  Один полный цикл — от одного фронта выхода 0 -> 100 % до
//  следующего такого фронта. Первый завершённый цикл (выход на
//  уставку) в расчёт не входит.
// ============================================================
namespace pidtune {

struct Config {
    double setpoint = 0.0;      // уставка теста, °C
    double hys = 1.0;           // HYS.C — полная ширина гистерезиса, °C (заводское 1)
    double maxTemp = 0.0;       // защитный предел, °C (0 = не задан)
    int    maxTimeSec = 4 * 3600;
    bool   autoCycles = true;   // true — сам решает по устойчивости; false — ровно minCycles
    int    minCycles = 3;       // ручное число полных циклов 3..5
    bool   preheatEnabled = true; // шаг 1 — предварительный прогрев
    double preheatTemp = 0.0;   // температура прогрева, °C (по умолчанию 90 % уставки)
    int    preheatRampMin = 30; // время выхода на температуру прогрева, мин
    int    preheatHoldMin = 15; // выдержка при температуре прогрева, мин
    double thpSec = 1.0;        // tHP — для будущего ПИД, в CPr не участвует
    double tlSec = 0.05;        // t.L — минимальная длительность импульса ШИМ
};

struct Cycle {
    double startTime = 0.0;     // время фронта 0 -> 100 %, с
    double endTime = 0.0;       // время следующего такого фронта, с
    double period = 0.0;        // с
    double onTime = 0.0;        // время выхода 100 %, с
    double dutyPct = 0.0;       // скважность, 0..100 %
    double tempMin = 0.0;       // минимум температуры за цикл, °C
    double tempMax = 0.0;       // максимум температуры за цикл, °C
    double amplitude = 0.0;     // полуразмах (max - min) / 2, °C
};

struct Recommendation {
    double pu = 0.0;            // период автоколебаний, с
    double amplitude = 0.0;     // полуразмах a, °C
    double dutyPct = 0.0;       // средняя фактическая скважность, %
    double ku = 0.0;            // критический коэффициент усиления
    double kc = 0.0;            // Kc = Ku / 2.2 (Tyreus-Luyben)
    double pb = 0.0;            // Pb = 1 / Kc, °C (полоса пропорциональности)
    double tiSec = 0.0;         // Ti = 2.2 * Pu, с
    double tdSec = 0.0;         // Td = Pu / 6.3, с
    double tdTi = 0.0;          // отношение Td / Ti (параметр td.ti прибора)
    double pNom = 0.0;          // оценка номинальной мощности по скважности, %
    double iMin = 0.0;          // смещение минимума интеграла от P.nom, % (рекомендуется -15)
    double iUPr = 0.0;          // смещение максимума интеграла от P.nom, % (рекомендуется +15)
    int    cyclesUsed = 0;      // сколько последних циклов усреднено
    // Качество выборки: медианный интервал опроса и число отсчётов на период.
    double sampleIntervalSec = 0.0;
    double samplesPerPeriod = 0.0;
    bool   pollTooRare = false;   // < 20 отсчётов на период — мало для скважности
    int    recommendedPollSec = 0; // рекомендуемый период опроса (целое, ≥1 с)
};

enum class Outcome {
    Running,
    Recommended,
    FinishedNoRecommendation
};

enum class NoRecommendationReason {
    None,
    UnstableCycles,
    AmplitudeTooSmall,
    OutOfRange
};

struct Result {
    Outcome outcome = Outcome::Running;
    NoRecommendationReason reason = NoRecommendationReason::None;
    bool stabilityConfirmed = false; // последние 3 цикла прошли критерии
    Recommendation rec;
    std::vector<Cycle> accepted;   // циклы без первого переходного
    int totalCompleted = 0;        // включая первый (пропущенный) цикл
};

class Analyzer {
public:
    explicit Analyzer(const Config& cfg);

    // Очередная точка успешного опроса. outputRaw — 0..1000 (0..100 %).
    // Некорректный выход и немонотонное время игнорируются.
    void addSample(double timeSec, double tempC, int outputRaw);

    const Result& result() const { return result_; }

    // Границы устойчивости последних трёх полных циклов (для журнала/тестов).
    // Возвращает false, если принятых циклов ещё меньше трёх.
    bool lastThreeStable(double* periodSpreadPct = nullptr,
                         double* amplitudeSpread = nullptr,
                         double* dutySpreadPct = nullptr) const;

private:
    void completeCycle(double timeSec, double tempC);
    void evaluate();
    bool buildRecommendation(int useN);

    Config cfg_;
    Result result_;
    bool   havePrev_ = false;
    int    prevOutput_ = -1;
    bool   inCycle_ = false;
    double startTime_ = 0.0;
    double fallTime_ = 0.0;
    bool   haveFall_ = false;
    double tempMin_ = 0.0;
    double tempMax_ = 0.0;
    double lastTime_ = 0.0;
    std::vector<double> sampleIntervals_; // интервалы между успешными опросами
};

// Медиана трёх значений (для 3 циклов — средний элемент).
double median3(double a, double b, double c);

} // namespace pidtune
