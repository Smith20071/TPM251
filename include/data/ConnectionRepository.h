#pragma once
#include <vector>
#include <string>
#include "data/Database.h"
#include "data/Models.h"

// ============================================================
//  Каналы связи: один COM-порт (RTU) или один TCP-шлюз.
//  Удалить канал, на котором есть печи, нельзя — сначала нужно
//  переназначить печи на другой канал или отключить их.
// ============================================================
class ConnectionRepository {
public:
    explicit ConnectionRepository(Database& db) : db_(db) {}

    // Все каналы (порядок: sort_order, id)
    bool listAll(std::vector<Connection>& out);

    // Только включённые (их и опрашиваем)
    bool listEnabled(std::vector<Connection>& out);

    bool getById(int id, Connection& out);

    // Сколько печей привязано к каналу
    bool countDevices(int id, int& out);

    bool insert(Connection& out);
    bool update(const Connection& c);
    bool remove(int id);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};
