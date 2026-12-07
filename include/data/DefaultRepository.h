#pragma once
#include <vector>
#include <string>
#include "data/Database.h"
#include "data/Models.h"

class DefaultRepository {
public:
    explicit DefaultRepository(Database& db) : db_(db) {}

    // Все шаблоны (включая hidden), с именами справочников, ГОСТ и группой
    bool listAll(std::vector<Default>& out);

    // Один шаблон по id, с шагами
    bool getById(int id, Default& out);

    // Найти по имени (для проверки дублей при импорте)
    bool findByName(const std::string& name, Default& out);

    // Проверить, существует ли шаблон с таким именем (быстро, без чтения шагов)
    bool existsByName(const std::string& name);

    // Найти все шаблоны для пары (material_id, mode_id) — для PartDialog
    bool listByMaterialAndMode(int materialId, int modeId, std::vector<Default>& out);

    // Вставить шаблон + шаги. При успехе out.id заполняется.
    bool insert(Default& out);

    // Обновить шаблон (шаги пересоздаются)
    bool update(const Default& d);

    // Скрыть (hidden=1)
    bool hide(int id);

    const std::string& lastError() const { return last_error_; }

private:
    bool loadSteps(int default_id, std::vector<DefaultStep>& out);
    bool replaceSteps(int default_id, const std::vector<DefaultStep>& steps);

    Database& db_;
    std::string last_error_;
};