#pragma once
#include <string>
#include <sqlite3.h>

class Database {
public:
    Database();
    ~Database();

    // RAII: копирование запрещено
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Открыть файл БД; true — успех
    bool open(const std::string& path);
    void close();

    sqlite3* handle() const { return db_; }
    bool isOpen() const { return db_ != nullptr; }
    const std::string& lastError() const { return last_error_; }

    // Выполнить SQL без возврата результата
    bool exec(const std::string& sql);

    // Создать схему, если БД пустая; true — успех
    bool initSchema();
    
    // Простые аксессоры для settings (text)
    std::string getSettingText(const std::string& key, const std::string& def = "");
    bool setSettingText(const std::string& key, const std::string& value);

private:
    sqlite3* db_ = nullptr;
    std::string last_error_;
};
