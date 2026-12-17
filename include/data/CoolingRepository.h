#pragma once
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class CoolingRepository {
public:
    explicit CoolingRepository(Database& db) : db_(db) {}

    // Все среды (включая hidden), сортировка: sort_order, name
    bool listAll(std::vector<Cooling>& out);

    // Только видимые (hidden=0) — для выпадающих списков
    bool listVisible(std::vector<Cooling>& out);

    // Получить по id
    bool getById(int id, Cooling& out);

    // Вставить; при успехе out.id заполняется
    bool insert(Cooling& out);

    // Обновить (по out.id)
    bool update(const Cooling& c);

    // Скрыть (hidden=1) — «мягкое удаление»
    bool hide(int id);

    // Задать порядок: sort_order = 1..N по переданному списку id
    bool setOrder(const std::vector<int>& orderedIds);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
