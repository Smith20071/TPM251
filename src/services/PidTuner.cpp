#include "services/PidTuner.h"

#include <algorithm>
#include <cmath>

namespace pidtune {

namespace {
constexpr double kPi = 3.14159265358979323846;

double medianOf(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    if (n == 0) return 0.0;
    if (n % 2 == 1) return v[n / 2];
    return (v[n / 2 - 1] + v[n / 2]) / 2.0;
}
}

double median3(double a, double b, double c) {
    if (a > b) std::swap(a, b);
    if (b > c) std::swap(b, c);
    if (a > b) std::swap(a, b);
    return b;
}

Analyzer::Analyzer(const Config& cfg) : cfg_(cfg) {
    if (cfg_.minCycles < 3) cfg_.minCycles = 3;
    if (cfg_.minCycles > 5) cfg_.minCycles = 5;
    if (cfg_.hys < 0.0) cfg_.hys = 0.0;
}

void Analyzer::addSample(double timeSec, double tempC, int outputRaw) {
    if (!std::isfinite(timeSec) || !std::isfinite(tempC)) return;
    if (outputRaw != 0 && outputRaw != 1000) return; // авария проверяется выше
    if (havePrev_ && timeSec <= lastTime_) return;
    if (havePrev_) sampleIntervals_.push_back(timeSec - lastTime_);
    lastTime_ = timeSec;

    if (!havePrev_) {
        havePrev_ = true;
        prevOutput_ = outputRaw;
        if (outputRaw == 1000 && !inCycle_) {
            inCycle_ = true;
            startTime_ = timeSec;
            fallTime_ = 0.0;
            haveFall_ = false;
            tempMin_ = tempMax_ = tempC;
        }
        return;
    }

    const bool rising = (prevOutput_ == 0 && outputRaw == 1000);
    if (rising) {
        if (inCycle_)
            completeCycle(timeSec, tempC);
        inCycle_ = true;
        startTime_ = timeSec;
        fallTime_ = 0.0;
        haveFall_ = false;
        tempMin_ = tempMax_ = tempC;
    } else if (inCycle_) {
        tempMin_ = std::min(tempMin_, tempC);
        tempMax_ = std::max(tempMax_, tempC);
        if (prevOutput_ == 1000 && outputRaw == 0 && !haveFall_) {
            fallTime_ = timeSec;
            haveFall_ = true;
        }
    }

    prevOutput_ = outputRaw;
}

void Analyzer::completeCycle(double timeSec, double tempC) {
    tempMin_ = std::min(tempMin_, tempC);
    tempMax_ = std::max(tempMax_, tempC);

    const double period = timeSec - startTime_;
    if (period <= 0.0 || !haveFall_) return;

    Cycle c;
    c.startTime = startTime_;
    c.endTime = timeSec;
    c.period = period;
    c.onTime = std::max(0.0, std::min(fallTime_ - startTime_, period));
    c.dutyPct = 100.0 * c.onTime / period;
    c.tempMin = tempMin_;
    c.tempMax = tempMax_;
    c.amplitude = (tempMax_ - tempMin_) / 2.0;

    ++result_.totalCompleted;
    // Первый полный цикл — переходный процесс выхода на уставку, пропускаем.
    if (result_.totalCompleted == 1) return;

    result_.accepted.push_back(c);
    evaluate();
}

bool Analyzer::lastThreeStable(double* periodSpreadPct,
                               double* amplitudeSpread,
                               double* dutySpreadPct) const {
    const int n = static_cast<int>(result_.accepted.size());
    if (n < 3) return false;
    const Cycle& a = result_.accepted[n - 3];
    const Cycle& b = result_.accepted[n - 2];
    const Cycle& c = result_.accepted[n - 1];

    const double pMed = median3(a.period, b.period, c.period);
    const double aMed = median3(a.amplitude, b.amplitude, c.amplitude);
    if (pMed <= 0.0) return false;

    const double pMax = std::max({ a.period, b.period, c.period });
    const double pMin = std::min({ a.period, b.period, c.period });
    const double aMax = std::max({ a.amplitude, b.amplitude, c.amplitude });
    const double aMin = std::min({ a.amplitude, b.amplitude, c.amplitude });
    const double dMax = std::max({ a.dutyPct, b.dutyPct, c.dutyPct });
    const double dMin = std::min({ a.dutyPct, b.dutyPct, c.dutyPct });

    const double pSpreadPct = (pMax - pMin) / pMed * 100.0;
    const double aSpread = aMax - aMin;
    const double dSpreadPct = dMax - dMin;

    if (periodSpreadPct) *periodSpreadPct = pSpreadPct;
    if (amplitudeSpread) *amplitudeSpread = aSpread;
    if (dutySpreadPct) *dutySpreadPct = dSpreadPct;

    const double ampLimit = std::max(0.10 * aMed, 0.5);
    return pSpreadPct <= 10.0 + 1e-9 &&
           aSpread <= ampLimit + 1e-9 &&
           dSpreadPct <= 5.0 + 1e-9;
}

void Analyzer::evaluate() {
    if (result_.outcome != Outcome::Running) return;
    const int n = static_cast<int>(result_.accepted.size());
    if (n < 3) return;

    if (cfg_.autoCycles) {
        // Автоматический режим: после каждых новых трёх проверяем устойчивость
        // последних трёх циклов. Жёсткого предела 5 циклов нет — продолжаем
        // до устойчивости или до max_time (его контролирует PidTestController).
        if (!lastThreeStable()) return;
        result_.stabilityConfirmed = true;
        if (buildRecommendation(3)) {
            result_.outcome = Outcome::Recommended;
        } else {
            result_.outcome = Outcome::FinishedNoRecommendation;
        }
        return;
    }

    // Ручной режим: пользователь явно задал число полных циклов (3..5).
    // После их накопления считаем рекомендацию по всем этим циклам; если
    // последние три не прошли критерии — результат будет с предупреждением.
    if (n < cfg_.minCycles) return;
    result_.stabilityConfirmed = lastThreeStable();
    if (buildRecommendation(n)) {
        result_.outcome = Outcome::Recommended;
    } else {
        result_.outcome = Outcome::FinishedNoRecommendation;
    }
}

bool Analyzer::buildRecommendation(int useN) {
    const int n = static_cast<int>(result_.accepted.size());
    if (n < 3) return false;
    if (useN < 3) useN = 3;
    if (useN > n) useN = n;
    std::vector<double> periods, amps, duties;
    for (int i = n - useN; i < n; ++i) {
        periods.push_back(result_.accepted[i].period);
        amps.push_back(result_.accepted[i].amplitude);
        duties.push_back(result_.accepted[i].dutyPct);
    }

    Recommendation r;
    r.pu = medianOf(periods);
    r.amplitude = medianOf(amps);
    double sumDuty = 0.0;
    for (double d : duties) sumDuty += d;
    r.dutyPct = sumDuty / static_cast<double>(duties.size());
    r.cyclesUsed = useN;

    // Качество измерения. Один отсчёт на период даёт шаг квантования
    // скважности ≈ 100/N процентных пунктов; для надёжной проверки критерия
    // ±5 п.п. нужно не менее 20 отсчётов на период. Это диагностика, саму
    // рекомендацию она не отменяет, но результат помечается предупреждением.
    r.sampleIntervalSec = medianOf(sampleIntervals_);
    r.samplesPerPeriod = (r.sampleIntervalSec > 0.0)
        ? r.pu / r.sampleIntervalSec : 0.0;
    r.pollTooRare = (r.samplesPerPeriod > 0.0 && r.samplesPerPeriod < 20.0);
    if (r.pollTooRare) {
        // Период опроса в настройках целый, минимум 1 с.
        r.recommendedPollSec = static_cast<int>(std::floor(r.pu / 20.0));
        if (r.recommendedPollSec < 1) r.recommendedPollSec = 1;
    }

    const double eps = cfg_.hys / 2.0;
    if (!(r.amplitude > 0.0) || r.amplitude <= eps + 1e-12) {
        result_.reason = NoRecommendationReason::AmplitudeTooSmall;
        return false;
    }

    // Описывающая функция реле 0..1 (M = 0.5) с гистерезисом полной ширины HYS.C
    // (переключение при отклонении ±HYS.C/2): Ku = (4M/(pi*a)) * sqrt(1-(eps/a)^2).
    const double ratio = eps / r.amplitude;
    const double ku = (4.0 * 0.5 / (kPi * r.amplitude)) *
                      std::sqrt(std::max(0.0, 1.0 - ratio * ratio));
    if (!(ku > 0.0)) {
        result_.reason = NoRecommendationReason::OutOfRange;
        return false;
    }

    // Tyreus-Luyben PID (первая рекомендация; Ziegler-Nichols не используем).
    r.ku = ku;
    r.kc = ku / 2.2;
    r.pb = 1.0 / r.kc;             // Pb = 1/Kc, °C (полоса пропорциональности)
    r.tiSec = 2.2 * r.pu;          // Ti, с
    r.tdSec = r.pu / 6.3;          // Td, с
    r.tdTi = (r.tiSec > 0.0) ? (r.tdSec / r.tiSec) : 0.0;
    // P.nom в ТРМ251 — целое число процентов; i.min/i.UPr — целые смещения
    // относительно P.nom. Округляем оценку по средней скважности до целого.
    r.pNom = std::max(0.0, std::min(100.0, std::round(r.dutyPct)));
    // В ТРМ251 i.min/i.UPr при заданном P.nom — это СМЕЩЕНИЯ относительно
    // номинальной мощности (пример руководства: P.nom=60, пределы 50..70 %
    // задаются как i.min=-10 %, i.UPr=+10 %). Поэтому рекомендация ±15
    // процентных пунктов вокруг P.nom — это i.min = -15 %, i.UPr = +15 %,
    // а не абсолютные P.nom ± 15.
    r.iMin = -15.0;
    r.iUPr = 15.0;

    // Допустимые диапазоны ТРМ251: Pb 0.001..9999, ti до 1092 минут,
    // td.ti 0..0.3. Рекомендацию вне диапазонов не выдаём.
    if (!(r.pb >= 0.001 && r.pb <= 9999.0) ||
        !(r.tiSec > 0.0 && r.tiSec <= 1092.0 * 60.0) ||
        !(r.tdTi >= 0.0 && r.tdTi <= 0.3)) {
        result_.reason = NoRecommendationReason::OutOfRange;
        return false;
    }

    result_.rec = r;
    result_.reason = NoRecommendationReason::None;
    return true;
}

} // namespace pidtune
