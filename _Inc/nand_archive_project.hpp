#pragma once

#include "mt29f4g.hpp"

namespace nand_archive {

template<class Ram>
void readBadBlocks(Ram& ram, void* out, uint8_t count) {
    memset(out, 0xFF, uint16_t(count) * sizeof(uint16_t));
    ram.NAND_CheckBadBlocks(static_cast<uint16_t*>(out), count);
}

template<class Model, class Ram>
bool readModel(Ram& ram, void* out) {
    param_page_t info;
    if (!ram.NAND_Read_Param_Page(&info)) return false;
    Model& m = *static_cast<Model*>(out);
    memset(&m, 0xFF, sizeof m);
    memcpy(m.manufacturer, info.manufacturer, sizeof m.manufacturer);
    memcpy(m.model, info.model, sizeof m.model);
    m.data_bytes_per_page = info.data_bytes_per_page;
    m.spare_bytes_per_page = info.spare_bytes_per_page;
    m.pages_per_block = info.pages_per_block;
    m.blocks_per_lun = info.blocks_per_lun;
    m.max_bad_blocks_per_lun = info.max_bad_blocks_per_lun;
    m.guarenteed_valid_blocks = info.guarenteed_valid_blocks;
    return true;
}

}
