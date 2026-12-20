#pragma once
#include <string>
#include <vector>
#include <cstdint>

// ============================================================
//  Общий интерфейс Modbus-транспорта.
//  Реализации: ModbusTcpClient (сеть) и ModbusRtuClient (COM-порт).
//  Канал связи владеет одним транспортом и опрашивает через него
//  все свои приборы, переключая адрес через setUnitId().
// ============================================================
class IModbusClient {
public:
    virtual ~IModbusClient() = default;

    virtual bool connect() = 0;
    virtual void disconnect() = 0;
    virtual bool isConnected() const = 0;

    // Адрес прибора на линии / unit id в MBAP
    virtual void setUnitId(int id) = 0;

    // Функция 0x03
    virtual bool readHoldingRegisters(uint16_t startAddr, uint16_t count,
                                      std::vector<uint16_t>& out) = 0;

    // Функция 0x10
    virtual bool writeHoldingRegisters(uint16_t startAddr,
                                       const std::vector<uint16_t>& values) = 0;

    // Функция 0x06. Для оперативных параметров ТРМ251 (program/step и др.)
    // инструкция предписывает запись одиночного регистра, а не 0x10.
    virtual bool writeSingleRegister(uint16_t addr, uint16_t value) = 0;

    // Функция 0x05
    virtual bool writeSingleCoil(uint16_t addr, bool value) = 0;

    // Функция 0x01
    virtual bool readCoils(uint16_t startAddr, uint16_t count,
                           std::vector<bool>& out) = 0;

    // Два регистра -> float32
    virtual bool readFloat32(uint16_t addr, float& out) = 0;

    virtual const std::string& lastError() const = 0;
};
