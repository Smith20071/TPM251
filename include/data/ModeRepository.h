#pragma once
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class ModeRepository {
public:
    explicit ModeRepository(Database& db) : db_(db) {}

    // Все режимы (включая hidden), сортировка: sort_order, name
    bool listAll(std::vector<Mode>& out);

    // Только видимые (hidden=0) — для выпадающих списков
    bool listVisible(std::vector<Mode>& out);

    // Получить по id
    bool getById(int id, Mode& out);

    // Вставить; при успехе out.id заполняется
    bool insert(Mode& out);

    // Обновить (по out.id)
    bool update(const Mode& m);

    // Скрыть (hidden=1) — «мягкое удаление»
    bool hide(int id);

    // Задать порядок: sort_order = 1..N по переданному списку id
    bool setOrder(const std::vector<int>& orderedIds);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
