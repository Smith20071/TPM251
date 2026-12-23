#pragma once
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class DeviceRepository {
public:
    explicit DeviceRepository(Database& db) : db_(db) {}

    // Все 8 печей, сортировка: sort_order, id
    bool listAll(std::vector<Device>& out);

    // Одна печь по id (1..8)
    bool getById(int id, Device& out);

    // Обновить (по d.id). Записи фиксированы — insert/delete нет.
    bool update(const Device& d);

    // Разрешить/запретить обслуживание печи (галочка «Обслуживать» на плитке).
    // Отдельный запрос: настройки канала и адрес не трогаются.
    bool setService(int id, bool service);

    // Подбор ПИД: атомарно увеличить скрытый счётчик испытаний печи.
    bool incrementPidTestNo(int id, int& newNo);
    // Сохранить текст последнего результата теста (для вкладки после перезапуска).
    bool setPidLastResult(int id, const std::string& text);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
