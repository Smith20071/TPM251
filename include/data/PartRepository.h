#pragma once
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class PartRepository {
public:
    explicit PartRepository(Database& db) : db_(db) {}

    // Все рецепты, с именами справочников и шагами.
    // includeHidden = true — вместе со скрытыми (для администратора).
    bool listAll(std::vector<Part>& out, bool includeHidden = false);

    // Один рецепт по id, с шагами
    bool getById(int id, Part& out);

    // Вставить рецепт + шаги. При успехе out.id заполняется.
    bool insert(Part& out);

    // Обновить рецепт (шаги пересоздаются, updated_at обновляется)
    bool update(const Part& p);

    // Скрыть рецепт (физического удаления нет: на рецепты ссылаются карты)
    bool hide(int id, bool hidden = true);

    // Физическое удаление (только для служебных нужд, каскадно удалит шаги)
    bool remove(int id);

    const std::string& lastError() const { return last_error_; }

private:
    bool loadSteps(int part_id, std::vector<Step>& out);
    bool replaceSteps(int part_id, const std::vector<Step>& steps);

    Database& db_;
    std::string last_error_;
};
