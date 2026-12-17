#pragma once
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class MaterialRepository {
public:
    explicit MaterialRepository(Database& db) : db_(db) {}

    // Все материалы (включая hidden), сортировка: sort_order, name
    bool listAll(std::vector<Material>& out);

    // Только видимые (hidden=0) — для выпадающих списков
    bool listVisible(std::vector<Material>& out);

    // Получить по id
    bool getById(int id, Material& out);

    // Вставить; при успехе out.id заполняется
    bool insert(Material& out);

    // Обновить (по out.id)
    bool update(const Material& m);

    // Скрыть (hidden=1) — «мягкое удаление»
    bool hide(int id);

    // Задать порядок: sort_order = 1..N по переданному списку id (одна
    // транзакция). Скрытые записи тоже могут входить в список.
    bool setOrder(const std::vector<int>& orderedIds);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
