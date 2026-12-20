#pragma once
#include <vector>
#include <string>
#include "data/Database.h"
#include "data/Models.h"

class ExclusionRepository {
public:
    explicit ExclusionRepository(Database& db) : db_(db) {}

    // Все исключения (для админского просмотра)
    bool listAll(std::vector<Exclusion>& out);

    // Только общие исключения для всей марки (режим не задан: mode_id NULL/0).
    // Для вкладки «Точки» используйте listByMaterialAndMode (общие + режим).
    bool listByMaterial(int materialId, std::vector<Exclusion>& out);

    // Исключения для марки + операции (для проверки при расчёте)
    bool listByMaterialAndMode(int materialId, int modeId, std::vector<Exclusion>& out);

    // Вставить / обновить / удалить
    bool insert(Exclusion& out);
    bool update(const Exclusion& e);
    bool remove(int id);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
