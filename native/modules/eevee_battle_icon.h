// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_details.h"
#include "texture_blocks.h"

extern "C" bool EeveeScaleFightIcon(const uint8_t* source, uint8_t* target, unsigned scale);

namespace eevee {

inline constexpr std::string_view FightIconKey = "module:eevee-battle:fight";

inline bool LoadFightIcon(const EdenDsmodHostApi& host, void* receiver, EdenDsmodImageSink sink) {
    const auto archive = ReadDetailsFile(host,
        "romfs:/bin/app/battle/bin/battle_command_00.arc#timg/__Combined.bntx", 4 * 1024 * 1024);
    const auto entry = FindIconTexture(archive, "battle_command_battle_off_00^q", false);
    constexpr int width = 100, height = 100, scale = 6;
    if (!entry || ReadLittleEndian<uint16_t>(archive, entry + 0x12) != 0 ||
        ReadLittleEndian<uint32_t>(archive, entry + 0x1c) >> 8 != 0x1c ||
        ReadLittleEndian<uint32_t>(archive, entry + 0x24) != width ||
        ReadLittleEndian<uint32_t>(archive, entry + 0x28) != height ||
        ReadLittleEndian<uint32_t>(archive, entry + 0x58) != 0x05040302)
        return false;
    const auto mip_table = ReadLittleEndian<uint64_t>(archive, entry + 0x70);
    if (!Contains(archive, mip_table, 8))
        return false;
    const auto offset = ReadLittleEndian<uint64_t>(archive, mip_table);
    const auto size = ReadLittleEndian<uint32_t>(archive, entry + 0x50);
    const auto layout = ReadLittleEndian<uint32_t>(archive, entry + 0x34) & 7;
    if (layout > 5 || !Contains(archive, offset, size))
        return false;

    std::vector<uint8_t> pixels(width * height * 4);
    constexpr size_t block_bytes = 16;
    constexpr size_t gobs_per_row = (width / 4 * block_bytes + 63) / 64;
    for (int row = 0; row < height / 4; ++row) {
        for (int col = 0; col < width / 4; ++col) {
            const auto block = texture_blocks::BlockLinear(col * block_bytes, row, gobs_per_row, layout);
            if (block + block_bytes > size)
                return false;
            texture_blocks::DecodeBc3Block(archive.data() + offset + block,
                                         pixels.data() + (row * width + col) * 16, width * 4);
        }
    }

    std::vector<uint8_t> smooth(width * height * scale * scale * 4);
    if (!EeveeScaleFightIcon(pixels.data(), smooth.data(), scale))
        return false;
    sink(receiver, width * scale, height * scale, smooth.data(), smooth.size());
    return true;
}

} // namespace eevee
