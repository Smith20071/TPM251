#pragma once

// Номер локальной сборки. Увеличивается скриптом tools/build_local_update.py
// при каждой тестовой сборке; публичная версия (Version.h) при этом не меняется.
namespace heatcontrol {
inline constexpr int kBuildNumber = 15;
}
