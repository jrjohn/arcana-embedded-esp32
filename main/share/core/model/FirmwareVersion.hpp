#pragma once

#include <cstdint>

namespace Arcana {

/// Running firmware version. Bumped by release-please (release-please-config.json
/// extra-files); OTA refuses any signed image whose version is not greater than this.
constexpr const char kFirmwareVersionString[] = "1.5.3"; // x-release-please-version

} // namespace Arcana
