#pragma once
#include <string>
#include <vector>

#include "data/Models.h"

// ============================================================
//  Адресация ТРМ251 на одной линии связи (п. 7.10.2 инструкции).
//
//  Прибор с базовым адресом Addr занимает 8 адресов: Addr .. Addr+7.
//  Поэтому базовый адрес другого ТРМ251 на той же линии не должен
//  попадать в этот диапазон. На одной линии базовые адреса задают
//  с шагом 8: 16, 24, 32, ...
//
//  Проверка только предупреждает: сохранить можно любой адрес.
// ============================================================
namespace tpm251addr {

constexpr int kReservedCount = 8;               // адресов на один ТРМ251
constexpr int kMaxOffset = kReservedCount - 1;  // 7
constexpr int kDefaultBase = 16;

inline int lastAddress(int base) { return base + kMaxOffset; }

// Пересекаются ли диапазоны [a .. a+7] и [b .. b+7].
inline bool rangesOverlap(int a, int b) {
    return a <= b + kMaxOffset && b <= a + kMaxOffset;
}

// Печь на том же интерфейсе, чей диапазон адресов пересекается с диапазоном
// проверяемого адреса.
struct DeviceAddressConflict {
    int         device_id = 0;
    std::string name;               // UTF-8
    int         addr = 0;           // её базовый адрес
    bool        same_address = false;
};

// Находит конфликты для печи selfId с адресом addr на интерфейсе connectionId.
// Учитываются все печи на этом интерфейсе, независимо от enable/service.
// Сама печь и печи без интерфейса (connection_id == 0) не учитываются.
std::vector<DeviceAddressConflict> findAddressConflicts(
    const std::vector<Device>& devices, int selfId,
    int connectionId, int addr);

// Предупреждение для формы печи: перечень конфликтов и пояснение, почему
// адрес нельзя использовать. Текст в UTF-8. Пустая строка — конфликтов нет.
std::string formatAddressConflictWarning(
    const std::vector<Device>& devices, int selfId,
    int connectionId, int addr, const std::string& connectionName);

// Сводка конфликтов по всем печам для окна «Устройства». Текст в UTF-8.
// Пустая строка — конфликтов нет.
std::string formatAllAddressConflicts(
    const std::vector<Device>& devices,
    const std::vector<Connection>& connections);

// Короткая подсказка о правиле адресации (UTF-8) для окна «Устройства».
std::string addressRuleHint();

} // namespace tpm251addr
