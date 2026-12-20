#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "modbus/IModbusClient.h"

// ============================================================
//  Минимальный Modbus TCP клиент (Winsock, без внешних зависимостей).
//  Поддерживает функции:
//    0x01 — Read Coils
//    0x03 — Read Holding Registers
//    0x05 — Write Single Coil
//    0x06 — Write Single Register
//    0x10 — Write Multiple Holding Registers
//  Ошибки — через коды возврата + lastError().
// ============================================================
class ModbusTcpClient : public IModbusClient {
public:
    enum class WordOrder {
        BigEndian,     // ТРМ251: high word в младшем адресе (по умолчанию)
        LittleEndian   // low word в младшем адресе
    };

    ModbusTcpClient(const std::string& host, int port, int unitId,
                    int timeoutMs = 1000,
                    WordOrder order = WordOrder::BigEndian);
    ~ModbusTcpClient();

    // RAII: копирование запрещено
    ModbusTcpClient(const ModbusTcpClient&) = delete;
    ModbusTcpClient& operator=(const ModbusTcpClient&) = delete;

    // Соединение
    bool connect() override;
    void disconnect() override;
    bool isConnected() const override { return sock_ != static_cast<uintptr_t>(-1); }

    // Unit id в MBAP: на одном шлюзе может быть несколько приборов
    void setUnitId(int id) override { unitId_ = id; }

    // Функция 0x03
    bool readHoldingRegisters(uint16_t startAddr, uint16_t count,
                              std::vector<uint16_t>& out) override;

    // Функция 0x10
    bool writeHoldingRegisters(uint16_t startAddr,
                               const std::vector<uint16_t>& values) override;

    // Функция 0x06
    bool writeSingleRegister(uint16_t addr, uint16_t value) override;

    // Функция 0x05
    bool writeSingleCoil(uint16_t addr, bool value) override;

    // Функция 0x01
    bool readCoils(uint16_t startAddr, uint16_t count,
                   std::vector<bool>& out) override;

    // Удобная обёртка: читает 2 регистра, склеивает в float32
    // с учётом wordOrder, заданного в конструкторе
    bool readFloat32(uint16_t addr, float& out) override;

    const std::string& lastError() const override { return lastError_; }

private:
    // Внутренняя транзакция: отправить PDU (без MBAP), получить ответ PDU
    bool transaction(uint8_t function,
                     const std::vector<uint8_t>& requestData,
                     std::vector<uint8_t>& responseData);

    // Служебные
    bool ensureConnected();
    void setError(const std::string& msg);

    std::string  host_;
    int          port_;
    int          unitId_;
    int          timeoutMs_;
    WordOrder    wordOrder_;
    uint16_t     transactionId_;   // автоинкремент
    uintptr_t    sock_;            // SOCKET (для Windows — UINT_PTR)
    std::string  lastError_;
};
