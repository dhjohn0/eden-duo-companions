// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_details.h"
#include "texture_blocks.h"

#include <cmath>

namespace eevee {

inline constexpr std::string_view FightIconKey = "module:eevee-battle:fight";

inline float CubicTextureWeight(float distance) {
    const float x = std::abs(distance);
    if (x < 1)
        return 1 + x * x * (-2.5f + 1.5f * x);
    if (x < 2)
        return 2 + x * (-4 + x * (2.5f - 0.5f * x));
    return 0;
}

inline bool LoadFightIcon(const EdenDsmodHostApi& host, void* receiver, EdenDsmodImageSink sink) {
    const auto archive = ReadDetailsFile(host,
        "romfs:/bin/app/battle/bin/battle_command_00.arc#timg/__Combined.bntx", 4 * 1024 * 1024);
    const auto entry = FindIconTexture(archive, "battle_command_battle_off_00^q", false);
    constexpr int width = 100, height = 100, scale = 4;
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

    // Filter premultiplied RGB so the transparent edge cannot introduce a dark rim.
    std::vector<uint8_t> smooth(width * height * scale * scale * 4);
    for (int y = 0; y < height * scale; ++y) {
        const float sy = (y + 0.5f) / scale - 0.5f;
        const int iy = static_cast<int>(std::floor(sy));
        for (int x = 0; x < width * scale; ++x) {
            const float sx = (x + 0.5f) / scale - 0.5f;
            const int ix = static_cast<int>(std::floor(sx));
            std::array<float, 3> rgb{};
            float alpha = 0;
            for (int v = iy - 1; v <= iy + 2; ++v) {
                const int row = std::clamp(v, 0, height - 1);
                const float wy = CubicTextureWeight(sy - v);
                for (int u = ix - 1; u <= ix + 2; ++u) {
                    const int col = std::clamp(u, 0, width - 1);
                    const auto* pixel = pixels.data() + 4 * (row * width + col);
                    const float a = wy * CubicTextureWeight(sx - u) * pixel[3];
                    alpha += a;
                    for (size_t c = 0; c < rgb.size(); ++c)
                        rgb[c] += a * pixel[c];
                }
            }
            auto* pixel = smooth.data() + 4 * (y * width * scale + x);
            pixel[3] = static_cast<uint8_t>(std::lround(std::clamp(alpha, 0.f, 255.f)));
            if (pixel[3]) {
                for (size_t c = 0; c < rgb.size(); ++c)
                    pixel[c] = static_cast<uint8_t>(std::lround(std::clamp(rgb[c] / alpha, 0.f, 255.f)));
            }
        }
    }
    sink(receiver, width * scale, height * scale, smooth.data(), smooth.size());
    return true;
}

} // namespace eevee
