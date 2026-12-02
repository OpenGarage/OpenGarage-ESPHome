// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Arduino.h>

namespace esphome::opengarage {

// Dedicated to the supported ESP8266 4M/1M layout. The release size gate
// keeps staging in both directions clear of these two sectors.
class Sec2Flash {
 public:
  static constexpr uint32_t start = 0x1ff000;
  static constexpr unsigned sector_size = 4096;

  bool read(unsigned bank, unsigned offset, void *dst, unsigned count) {
    return permitted(bank, offset, count) &&
           ESP.flashRead(start + bank * sector_size + offset,
                         static_cast<uint8_t *>(dst), count);
  }

  bool program(unsigned bank, unsigned offset, const void *src, unsigned count) {
    return permitted(bank, offset, count) &&
           ESP.flashWrite(start + bank * sector_size + offset,
                          static_cast<const uint8_t *>(src), count);
  }

  bool erase(unsigned bank) {
    return permitted(bank, 0, sector_size) &&
           ESP.flashEraseSector(start / sector_size + bank);
  }

 private:
  static bool permitted(unsigned bank, unsigned offset, unsigned count) {
    static const bool supported = ESP.getFlashChipSize() == 0x400000 &&
                                  ESP.getFlashChipRealSize() >= 0x400000;
    return supported && bank < 2 && offset <= sector_size && count <= sector_size - offset &&
           (offset % 4 == 0) && (count % 4 == 0);
  }
};

}  // namespace esphome::opengarage
