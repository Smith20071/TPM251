#include "modbus/ModbusRtuClient.h"
#include "modbus/ModbusHex.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <string>

namespace {

// CRC16 Modbus: полином 0xA001, начальное значение 0xFFFF
uint16_t crc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x0001) crc = static_cast<uint16_t>((crc >> 1) ^ 0xA001);
            else              crc = static_cast<uint16_t>(crc >> 1);
        }
    }
    return crc;
}

BYTE toWinParity(ModbusRtuClient::Parity p) {
    switch (p) {
    case ModbusRtuClient::Parity::Even: return EVENPARITY;
    case ModbusRtuClient::Parity::Odd:  return ODDPARITY;
    default:                            return NOPARITY;
    }
}

} // namespace

// ============================================================
//  Конструктор / деструктор
// ============================================================
ModbusRtuClient::ModbusRtuClient(const std::string& portName, int baudRate,
                                 int unitId, int timeoutMs, Parity parity,
                                 WordOrder order)
    : portName_(portName)
    , baudRate_(baudRate > 0 ? baudRate : 9600)
    , unitId_(unitId)
    , timeoutMs_(timeoutMs > 0 ? timeoutMs : 1000)
    , parity_(parity)
    , wordOrder_(order)
    , handle_(kInvalid)
{
}

ModbusRtuClient::~ModbusRtuClient() {
    disconnect();
}

void ModbusRtuClient::setError(const std::string& msg) {
    lastError_ = msg;
}

// ============================================================
//  Открытие / закрытие порта
// ============================================================
bool ModbusRtuClient::connect() {
    disconnect();
    lastError_.clear();

    if (portName_.empty()) {
        setError("порт не задан");
        return false;
    }

    // Для COM10 и выше Win32 требует префикс "\\\\.\\"
    std::string path = portName_;
    if (path.rfind("\\\\.\\", 0) != 0)
        path = "\\\\.\\" + path;

    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                           0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        setError(portName_ + ": не удалось открыть порт (код " +
                 std::to_string(GetLastError()) + "). "
                 "Порт занят другой программой?");
        return false;
    }

    DCB dcb{};
    dcb.DCBlength = sizeof(DCB);
    if (!GetCommState(h, &dcb)) {
        setError(portName_ + ": GetCommState, код " + std::to_string(GetLastError()));
        CloseHandle(h);
        return false;
    }

    dcb.BaudRate    = static_cast<DWORD>(baudRate_);
    dcb.ByteSize    = 8;
    dcb.Parity      = toWinParity(parity_);
    dcb.fParity     = (parity_ != Parity::None) ? TRUE : FALSE;
    dcb.StopBits    = ONESTOPBIT;
    dcb.fBinary     = TRUE;
    dcb.fNull       = FALSE;
    dcb.fAbortOnError = FALSE;
    // Управление потоком выключено: у USB-RS485 направление обычно
    // переключает сам переходник, но RTS держим поднятым - так работают
    // почти все такие адаптеры.
    dcb.fOutxCtsFlow    = FALSE;
    dcb.fOutxDsrFlow    = FALSE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fDtrControl     = DTR_CONTROL_ENABLE;
    // Направление в USB-RS485 управляется линией RTS: драйвер сам поднимает
    // её на время передачи и опускает на приём. Если держать RTS высоким
    // постоянно, переходник вообще не слышит линию.
    dcb.fRtsControl     = RTS_CONTROL_TOGGLE;
    dcb.fOutX           = FALSE;
    dcb.fInX            = FALSE;
    dcb.fErrorChar      = FALSE;
    dcb.fNull           = FALSE;

    if (!SetCommState(h, &dcb)) {
        setError(portName_ + ": SetCommState, код " + std::to_string(GetLastError()));
        CloseHandle(h);
        return false;
    }

    COMMTIMEOUTS ct{};
    ct.ReadIntervalTimeout         = 50;          // пауза между байтами
    ct.ReadTotalTimeoutMultiplier  = 0;
    ct.ReadTotalTimeoutConstant    = static_cast<DWORD>(timeoutMs_);
    ct.WriteTotalTimeoutMultiplier = 0;
    ct.WriteTotalTimeoutConstant   = static_cast<DWORD>(timeoutMs_);
    if (!SetCommTimeouts(h, &ct)) {
        setError(portName_ + ": SetCommTimeouts, код " + std::to_string(GetLastError()));
        CloseHandle(h);
        return false;
    }

    SetupComm(h, 4096, 4096);

    handle_ = reinterpret_cast<uintptr_t>(h);
    purge();
    return true;
}

void ModbusRtuClient::disconnect() {
    if (handle_ != kInvalid) {
        CloseHandle(reinterpret_cast<HANDLE>(handle_));
        handle_ = kInvalid;
    }
}

void ModbusRtuClient::purge() {
    if (handle_ == kInvalid) return;
    PurgeComm(reinterpret_cast<HANDLE>(handle_), PURGE_RXCLEAR | PURGE_TXCLEAR);
}

bool ModbusRtuClient::ensureConnected() {
    if (isConnected()) return true;
    return connect();
}

// ============================================================
//  Низкоуровневые чтение/запись
// ============================================================
bool ModbusRtuClient::writeAll(const uint8_t* buf, size_t n) {
    HANDLE h = reinterpret_cast<HANDLE>(handle_);
    size_t sent = 0;
    while (sent < n) {
        DWORD written = 0;
        if (!WriteFile(h, buf + sent, static_cast<DWORD>(n - sent),
                       &written, nullptr)) {
            setError(portName_ + ": ошибка записи (код " +
                     std::to_string(GetLastError()) + ")");
            return false;
        }
        if (written == 0) {
            setError(portName_ + ": запись не выполнена");
            return false;
        }
        sent += written;
    }
    return true;
}

bool ModbusRtuClient::readExact(uint8_t* buf, size_t n) {
    HANDLE h = reinterpret_cast<HANDLE>(handle_);
    size_t got = 0;
    while (got < n) {
        DWORD read = 0;
        if (!ReadFile(h, buf + got, static_cast<DWORD>(n - got), &read, nullptr)) {
            setError(portName_ + ": ошибка чтения (код " +
                     std::to_string(GetLastError()) + ")");
            return false;
        }
        if (read == 0) {
            setError(portName_ + ": нет ответа (таймаут " +
                     std::to_string(timeoutMs_) + " мс)");
            return false;
        }
        got += read;
    }
    return true;
}

// ============================================================
//  Транзакция: кадр RTU с CRC
//  responseData — данные ответа без адреса, функции и CRC
//  (как у ModbusTcpClient: для 0x03 первый байт — byteCount).
// ============================================================
bool ModbusRtuClient::transaction(uint8_t function,
                                  const std::vector<uint8_t>& requestData,
                                  std::vector<uint8_t>& responseData) {
    responseData.clear();
    if (!ensureConnected()) return false;

    // Межкадровая пауза: 3.5 символа при 8N1 (11 бит на символ)
    int gapMs = static_cast<int>(3.5 * 11.0 * 1000.0 / baudRate_) + 1;
    if (gapMs < 2) gapMs = 2;

    std::vector<uint8_t> frame;
    frame.reserve(3 + requestData.size() + 2);
    frame.push_back(static_cast<uint8_t>(unitId_ & 0xFF));
    frame.push_back(function);
    frame.insert(frame.end(), requestData.begin(), requestData.end());
    const uint16_t crc = crc16(frame.data(), frame.size());
    frame.push_back(static_cast<uint8_t>(crc & 0xFF));
    frame.push_back(static_cast<uint8_t>((crc >> 8) & 0xFF));

    Sleep(static_cast<DWORD>(gapMs));
    if (!writeAll(frame.data(), frame.size())) return false;

    // --- Чтение ответа: сначала адрес и функция ---
    std::vector<uint8_t> raw(2);
    if (!readExact(raw.data(), 2)) return false;

    if (raw[0] != static_cast<uint8_t>(unitId_ & 0xFF)) {
        setError(portName_ + ": ответ от чужого адреса " +
                 std::to_string(raw[0]) + " (ждали " +
                 std::to_string(unitId_) + ")");
        return false;
    }

    size_t total = 0;
    if (raw[1] & 0x80) {
        total = 5;                      // адрес, функция, код, CRC(2)
    } else if (raw[1] == 0x03 || raw[1] == 0x01) {
        uint8_t byteCount = 0;
        if (!readExact(&byteCount, 1)) return false;
        raw.push_back(byteCount);
        total = 3 + byteCount + 2;
    } else if (raw[1] == 0x10 || raw[1] == 0x05 || raw[1] == 0x06) {
        total = 8;                      // адрес, функция, адрес(2), знач(2), CRC(2)
    } else {
        setError(portName_ + ": неожиданный код функции в ответе " +
                 modbus_text::hexByte(raw[1]));
        return false;
    }

    // Читаем остаток кадра: raw уже содержит 2 или 3 прочитанных байта
    if (raw.size() < total) {
        const size_t have = raw.size();
        raw.resize(total);
        if (!readExact(raw.data() + have, total - have)) return false;
    }

    // --- CRC ---
    const uint16_t rCrc = static_cast<uint16_t>(raw[total - 2])
                        | (static_cast<uint16_t>(raw[total - 1]) << 8);
    if (crc16(raw.data(), total - 2) != rCrc) {
        setError(portName_ + ": CRC не совпал (помехи на линии?)");
        return false;
    }

    // --- Исключение Modbus ---
    if (raw[1] & 0x80) {
        setError(portName_ + ": исключение Modbus " +
                 modbus_text::hexByte(raw[2]) + " (функция " +
                 modbus_text::hexByte(raw[1] & 0x7F) + ")");
        return false;
    }

    if (raw[1] != function) {
        setError(portName_ + ": код функции не совпал");
        return false;
    }

    responseData.assign(raw.begin() + 2, raw.begin() + total - 2);
    return true;
}

// ============================================================
//  Функции Modbus (API совпадает с ModbusTcpClient)
// ============================================================
bool ModbusRtuClient::readHoldingRegisters(uint16_t startAddr, uint16_t count,
                                           std::vector<uint16_t>& out) {
    out.clear();
    if (count == 0 || count > 125) {
        setError("count вне диапазона (1..125)");
        return false;
    }

    std::vector<uint8_t> req = {
        static_cast<uint8_t>((startAddr >> 8) & 0xFF),
        static_cast<uint8_t>(startAddr & 0xFF),
        static_cast<uint8_t>((count >> 8) & 0xFF),
        static_cast<uint8_t>(count & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x03, req, resp)) return false;

    if (resp.empty()) { setError("пустой ответ"); return false; }
    const uint8_t byteCount = resp[0];
    if (byteCount != count * 2 || resp.size() < 1u + byteCount) {
        setError(portName_ + ": неверная длина данных");
        return false;
    }

    out.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        const uint16_t v = (static_cast<uint16_t>(resp[1 + i * 2]) << 8)
                         |  static_cast<uint16_t>(resp[2 + i * 2]);
        out.push_back(v);
    }
    return true;
}

bool ModbusRtuClient::writeHoldingRegisters(uint16_t startAddr,
                                            const std::vector<uint16_t>& values) {
    if (values.empty() || values.size() > 123) {
        setError("число регистров вне диапазона (1..123)");
        return false;
    }

    std::vector<uint8_t> req;
    req.reserve(5 + values.size() * 2);
    req.push_back(static_cast<uint8_t>((startAddr >> 8) & 0xFF));
    req.push_back(static_cast<uint8_t>(startAddr & 0xFF));
    req.push_back(static_cast<uint8_t>((values.size() >> 8) & 0xFF));
    req.push_back(static_cast<uint8_t>(values.size() & 0xFF));
    req.push_back(static_cast<uint8_t>(values.size() * 2));
    for (uint16_t v : values) {
        req.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        req.push_back(static_cast<uint8_t>(v & 0xFF));
    }

    std::vector<uint8_t> resp;
    if (!transaction(0x10, req, resp)) return false;

    if (resp.size() < 4) { setError("короткий ответ на запись"); return false; }
    const uint16_t rAddr  = (static_cast<uint16_t>(resp[0]) << 8) | resp[1];
    const uint16_t rCount = (static_cast<uint16_t>(resp[2]) << 8) | resp[3];
    if (rAddr != startAddr || rCount != values.size()) {
        setError(portName_ + ": ответ на запись не совпал с запросом");
        return false;
    }
    return true;
}

bool ModbusRtuClient::writeSingleRegister(uint16_t addr, uint16_t value) {
    std::vector<uint8_t> req = {
        static_cast<uint8_t>((addr >> 8) & 0xFF),
        static_cast<uint8_t>(addr & 0xFF),
        static_cast<uint8_t>((value >> 8) & 0xFF),
        static_cast<uint8_t>(value & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x06, req, resp)) return false;

    if (resp.size() < 4) { setError("короткий ответ на запись регистра"); return false; }
    // Эхо 0x06 не проверяем: некоторые приборы/шлюзы возвращают в нём не
    // записанное значение, а текущее состояние. Достоверный результат даёт
    // чтение регистров, которое ChannelThread выполняет до пуска.
    return true;
}

bool ModbusRtuClient::writeSingleCoil(uint16_t addr, bool value) {
    const uint16_t v = value ? 0xFF00 : 0x0000;
    std::vector<uint8_t> req = {
        static_cast<uint8_t>((addr >> 8) & 0xFF),
        static_cast<uint8_t>(addr & 0xFF),
        static_cast<uint8_t>((v >> 8) & 0xFF),
        static_cast<uint8_t>(v & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x05, req, resp)) return false;

    if (resp.size() < 4) { setError("короткий ответ на запись катушки"); return false; }
    const uint16_t rAddr = (static_cast<uint16_t>(resp[0]) << 8) | resp[1];
    const uint16_t rVal  = (static_cast<uint16_t>(resp[2]) << 8) | resp[3];
    if (rAddr != addr || rVal != v) {
        setError(portName_ + ": ответ на запись катушки не совпал");
        return false;
    }
    return true;
}

bool ModbusRtuClient::readCoils(uint16_t startAddr, uint16_t count,
                                std::vector<bool>& out) {
    out.clear();
    if (count == 0 || count > 2000) {
        setError("count вне диапазона (1..2000)");
        return false;
    }

    std::vector<uint8_t> req = {
        static_cast<uint8_t>((startAddr >> 8) & 0xFF),
        static_cast<uint8_t>(startAddr & 0xFF),
        static_cast<uint8_t>((count >> 8) & 0xFF),
        static_cast<uint8_t>(count & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x01, req, resp)) return false;

    if (resp.empty()) { setError("пустой ответ"); return false; }
    const uint8_t byteCount = resp[0];
    const uint16_t expected = static_cast<uint16_t>((count + 7) / 8);
    if (byteCount != expected || resp.size() < 1u + byteCount) {
        setError(portName_ + ": неверная длина данных");
        return false;
    }

    out.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t byte = resp[1 + i / 8];
        out.push_back(((byte >> (i % 8)) & 0x01) != 0);
    }
    return true;
}

bool ModbusRtuClient::readFloat32(uint16_t addr, float& out) {
    std::vector<uint16_t> regs;
    if (!readHoldingRegisters(addr, 2, regs)) return false;
    if (regs.size() < 2) { setError("короткий ответ на float"); return false; }

    uint16_t hi = regs[0];
    uint16_t lo = regs[1];
    if (wordOrder_ == WordOrder::LittleEndian) {
        std::swap(hi, lo);
    }

    const uint32_t bits = (static_cast<uint32_t>(hi) << 16)
                        |  static_cast<uint32_t>(lo);
    std::memcpy(&out, &bits, sizeof(out));
    return true;
}
