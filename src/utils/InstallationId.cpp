#include "utils/InstallationId.h"
#include <sqlite3.h>
#include <cstdint>

namespace installation {

std::string generateId() {
    // sqlite3_randomness использует криптографически инициализированный
    // генератор SQLite; дополнительных зависимостей не требуется.
    std::uint64_t v = 0;
    do {
        sqlite3_randomness(static_cast<int>(sizeof(v)), &v);
        v %= 1000000000000ULL;
    } while (v < 100000000000ULL);   // ровно 12 цифр, первая не 0
    return std::to_string(v);
}

} // namespace installation
