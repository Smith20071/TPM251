#pragma once

#include "utils/Sha256.h"

#include <string>

// HMAC-SHA256 на основе уже имеющегося sha256::hash (hex-строка).
// Возвращает hex в нижнем регистре — как ожидает stats-сервер HeatControl.
namespace hmacsha256 {

inline std::string hexToBytesString(const std::string& hex) {
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    };
    std::string out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        out.push_back(static_cast<char>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    return out;
}

inline std::string hmacSha256Hex(const std::string& key, const std::string& message) {
    const size_t blockSize = 64;
    std::string k = key;
    if (k.size() > blockSize)
        k = hexToBytesString(sha256::hash(k));
    k.resize(blockSize, '\0');
    std::string inner(blockSize, '\0');
    std::string outer(blockSize, '\0');
    for (size_t i = 0; i < blockSize; ++i) {
        const unsigned char kb = static_cast<unsigned char>(k[i]);
        inner[i] = static_cast<char>(kb ^ 0x36);
        outer[i] = static_cast<char>(kb ^ 0x5c);
    }
    const std::string innerDigest = hexToBytesString(sha256::hash(inner + message));
    return sha256::hash(outer + innerDigest);
}

} // namespace hmacsha256
