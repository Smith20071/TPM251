#pragma once
#include <string>

namespace installation {
// Случайный 12-значный ID установки (первая цифра 1..9).
// Не является секретом или лицензионным ключом.
std::string generateId();
}
