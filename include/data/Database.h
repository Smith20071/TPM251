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

    // Открыть базу, проверив целостность, и при необходимости восстановить.
    //   0 — всё в порядке;
    //   1 — база была повреждена и восстановлена;
    //   2 — создана новая база, старая сохранена рядом;
    //  -1 — открыть не удалось.
    // report — что именно произошло (для лога и сообщения оператору).
    int openChecked(const std::string& path, std::string& report);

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
    // PRAGMA quick_check. busy=true — база занята другим процессом (не порча).
    bool quickCheck(std::string& problems, bool& busy);

    sqlite3* db_ = nullptr;
    std::string last_error_;
    std::string path_;
};
