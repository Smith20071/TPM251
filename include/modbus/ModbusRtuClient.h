#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "modbus/IModbusClient.h"

// ============================================================
//  Modbus RTU клиент для ОВЕН ТРМ251 через USB-RS485 (Win32 COM).
//  Поддерживает функции:
//    0x01 — Read Coils
//    0x03 — Read Holding Registers
//    0x05 — Write Single Coil
//    0x06 — Write Single Register
//    0x10 — Write Multiple Holding Registers
//  API намеренно совпадает с ModbusTcpClient, чтобы транспорт
//  можно было менять, не трогая логику опроса прибора.
//
//  Один экземпляр = один порт (линия RS485). Адрес прибора можно
//  менять на лету через setUnitId(): так один порт обслуживает
//  несколько приборов на одной линии.
// ============================================================
class ModbusRtuClient : public IModbusClient {
public:
    enum class WordOrder {
        BigEndian,     // ТРМ251: high word в младшем адресе (по умолчанию)
        LittleEndian
    };

    // Чётность кадра: 8N1 — как у ТРМ251 по умолчанию
    enum class Parity { None, Even, Odd };

    ModbusRtuClient(const std::string& portName,   // "COM3" или "\\\\.\\COM10"
                    int baudRate,
                    int unitId,
                    int timeoutMs = 1000,
                    Parity parity = Parity::None,
                    WordOrder order = WordOrder::BigEndian);
    ~ModbusRtuClient();

    // RAII: копирование запрещено
    ModbusRtuClient(const ModbusRtuClient&) = delete;
    ModbusRtuClient& operator=(const ModbusRtuClient&) = delete;

    // Соединение (открытие порта)
    bool connect() override;
    void disconnect() override;
    bool isConnected() const override { return handle_ != kInvalid; }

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

    // Обёртка: читает 2 регистра, склеивает в float32
    bool readFloat32(uint16_t addr, float& out) override;

    // Адрес прибора на линии (1..247)
    int  unitId() const { return unitId_; }
    void setUnitId(int id) override { unitId_ = id; }

    const std::string& portName() const { return portName_; }
    const std::string& lastError() const override { return lastError_; }

private:
    // Полный кадр запроса/ответа: адрес + функция + данные + CRC
    bool transaction(uint8_t function,
                     const std::vector<uint8_t>& requestData,
                     std::vector<uint8_t>& responseData);

    bool ensureConnected();
    bool writeAll(const uint8_t* buf, size_t n);
    bool readExact(uint8_t* buf, size_t n);
    void setError(const std::string& msg);
    void purge();

    static constexpr uintptr_t kInvalid = static_cast<uintptr_t>(-1);

    std::string portName_;
    int         baudRate_;
    int         unitId_;
    int         timeoutMs_;
    Parity      parity_;
    WordOrder   wordOrder_;
    uintptr_t   handle_;       // HANDLE как uintptr_t (чтобы .h не тянул windows.h)
    std::string lastError_;
};
