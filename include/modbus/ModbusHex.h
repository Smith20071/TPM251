#pragma once

#include <cstdio>
#include <string>

// Единое hex-форматирование кодов Modbus для текстов ошибок и журнала.
// Важно: std::to_string печатает десятичное число, поэтому после префикса
// «0x» его использовать нельзя (17 превращалось в «0x17» вместо «0x11»).
namespace modbus_text {

inline std::string hexByte(unsigned value) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "0x%02X", value & 0xFFu);
    return buf;
}

inline std::string hexWord(unsigned value) {
    char buf[12];
    std::snprintf(buf, sizeof(buf), "0x%04X", value & 0xFFFFu);
    return buf;
}

} // namespace modbus_text
