#pragma once
#include <vector>
#include <string>
#include "data/Database.h"
#include "data/Models.h"

class DefaultRouteRepository {
public:
    explicit DefaultRouteRepository(Database& db) : db_(db) {}

    // Все шаблонные карты (с именами через JOIN)
    bool listAll(std::vector<DefaultRoute>& out);

    // Карты для марки (с именами через JOIN), сортировка по середине диапазона твёрдости
    bool listByMaterial(int materialId, std::vector<DefaultRoute>& out);

    // Одна карта по id
    bool getById(int id, DefaultRoute& out);

    // Вставить / обновить / скрыть
    bool insert(DefaultRoute& out);
    bool update(const DefaultRoute& r);
    bool hide(int id);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};