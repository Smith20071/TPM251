#pragma once
#include <vector>
#include "data/Database.h"
#include "data/Models.h"

class UserRepository {
public:
    explicit UserRepository(Database& db) : db_(db) {}

    // --- Используется при входе ---
    bool findByName(const std::string& name, User& out);
    bool authenticate(const std::string& name,
                      const std::string& password, User& out);

    // --- CRUD ---
    // Все пользователи (включая hidden), сортировка: name
    bool listAll(std::vector<User>& out);

    // Один пользователь по id
    bool getById(int id, User& out);

    // Вставить нового пользователя. Поле out.password — открытый пароль,
    // репозиторий сам хеширует его перед записью. После успеха out.id заполняется,
    // out.password заменяется хешем.
    bool insert(User& out);

    // Обновить name, is_admin, hidden, notes (пароль не меняется).
    bool update(const User& u);

    // Установить новый пароль (открытый текст, хешируется внутри).
    bool setPassword(int id, const std::string& plainPassword);

    // Скрыть (hidden=1) — «мягкое удаление»
    bool hide(int id);

    const std::string& lastError() const { return last_error_; }

private:
    Database& db_;
    std::string last_error_;
};