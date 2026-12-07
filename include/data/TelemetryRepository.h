#pragma once
#include <string>
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class TelemetryRepository {
public:
    explicit TelemetryRepository(Database& db) : db_(db) {}

    // Точки печи за интервал [from, to] (ISO 8601), сортировка по возрастанию времени.
    // limit — максимальное количество точек (защита от «10 миллионов за год»).
    bool loadRange(int deviceId,
                   const std::string& from,
                   const std::string& to,
                   int limit,
                   std::vector<TelemetryPoint>& out);

    // Последние N точек печи (для быстрого «что было недавно»)
    bool loadLast(int deviceId, int limit, std::vector<TelemetryPoint>& out);

    // Самая ранняя и самая поздняя точки печи (для скролла и масштаба)
    bool getTimeRange(int deviceId, std::string& first, std::string& last);

    // Количество точек печи
    bool count(int deviceId, int& out);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};