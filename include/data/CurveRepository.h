#pragma once
#include <vector>
#include <string>
#include "data/Database.h"
#include "data/Models.h"

class CurveRepository {
public:
    explicit CurveRepository(Database& db) : db_(db) {}

    // Все точки для марки (сортировка по температуре)
    bool listByMaterial(int materialId, std::vector<CurvePoint>& out);

    // Точки для марки и конкретного режима отпуска.
    // modeId = 0 — все режимы марки.
    bool listByMaterialMode(int materialId, int modeId, std::vector<CurvePoint>& out);

    // Все точки (для отладки / админского просмотра)
    bool listAll(std::vector<CurvePoint>& out);

    // Кусочно-линейная интерполяция: температура отпуска для заданной твёрдости.
    // points — точки марки (все виды отпуска вместе), отсортированные по температуре.
    // Возвращает false, если твёрдость вне диапазона точек.
    static bool tempForHardness(const std::vector<CurvePoint>& points,
                                double targetHrc, int& outTemp);

    // Вставить точку
    bool insert(CurvePoint& out);

    // Обновить точку
    bool update(const CurvePoint& p);

    // Удалить точку
    bool remove(int id);

    // Количество точек для марки (для проверки «есть ли кривая»)
    bool countByMaterial(int materialId, int& out);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
