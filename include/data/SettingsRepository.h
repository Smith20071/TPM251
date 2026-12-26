#pragma once
#include <string>
#include "data/Database.h"
#include "data/Models.h"

class SettingsRepository {
public:
    explicit SettingsRepository(Database& db) : db_(db) {}

    // Загрузить единственную запись (создать с дефолтами, если её нет)
    bool load(AppSettings& out);

    // Сохранить (UPDATE по id=1)
    bool save(const AppSettings& s);

    // Вернуть ID установки, создав и сохранив его при первом обращении.
    // Пустая строка — ошибка (см. lastError()).
    std::string ensureInstallationId();

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
