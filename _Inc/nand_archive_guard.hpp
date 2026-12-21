#pragma once

#include <stdint.h>

namespace nand_archive {
// Micron M70A MT29F4G01ABAFD. The other ECC encodings are errors or reserved.
constexpr bool eccReadable(uint8_t status) {
    return (status & 0x70) == 0 || (status & 0x70) == 0x10 ||
           (status & 0x70) == 0x30 || (status & 0x70) == 0x50;
}
constexpr bool pending(uint16_t saved, uint16_t blocks, uint16_t start,
                       uint16_t end, uint16_t last) {
    return last < 0xFFFE && saved == last + 1 && blocks == 0 && start == end;
}
constexpr bool alignedTail(uint32_t boundary, uint16_t recordSize) {
    return recordSize && boundary % recordSize == 0;
}
}
