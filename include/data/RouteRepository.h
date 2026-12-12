#pragma once
#include <vector>
#include <string>
#include "data/Database.h"
#include "data/Models.h"

class RouteRepository {
public:
    explicit RouteRepository(Database& db) : db_(db) {}

    // Все фактические карты (с именами через JOIN)
    bool listAll(std::vector<Route>& out);

    // Карты для марки (с именами через JOIN)
    bool listByMaterial(int materialId, std::vector<Route>& out);

    // Одна карта по id
    bool getById(int id, Route& out);

    // Сколько карт ссылается на данный part (для логики «изменить/копия»)
    bool countByPart(int partId, int& out);

    // Вставить / обновить / удалить
    bool insert(Route& out);
    bool update(const Route& r);
    bool remove(int id);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};