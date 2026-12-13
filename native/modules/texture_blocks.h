// SPDX-FileCopyrightText: Copyright 2026 blocker-3
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

namespace texture_blocks {

// The byte offset of element (x bytes, y rows) in a Tegra block-linear surface: GOBs of 64 bytes x 8 rows,
// stacked 2^block_height_log2 GOBs high into blocks laid out left to right, then down.
inline size_t BlockLinear(size_t x, size_t y, size_t gobs_per_row, uint32_t block_height_log2) {
    const size_t bh = size_t{1} << block_height_log2;
    return (y / (8 * bh)) * bh * gobs_per_row * 512 + (x / 64) * bh * 512 + ((y % (8 * bh)) / 8) * 512 +
           ((x % 64) / 32) * 256 + ((y % 8) / 2) * 64 + ((x % 32) / 16) * 32 + (y % 2) * 16 + (x % 16);
}

// One BC3 (DXT5) block into a 4x4 RGBA patch at `out` (row pitch `pitch` bytes).
inline void DecodeBc3Block(const uint8_t* b, uint8_t* out, size_t pitch) {
    uint8_t a[8];
    a[0] = b[0], a[1] = b[1];
    for (int i = 2; i < 8; ++i) {
        if (a[0] > a[1]) a[i] = static_cast<uint8_t>(((8 - i) * a[0] + (i - 1) * a[1]) / 7);
        else if (i < 6) a[i] = static_cast<uint8_t>(((6 - i) * a[0] + (i - 1) * a[1]) / 5);
        else a[i] = i == 6 ? 0 : 255;
    }
    uint64_t ai = 0;
    for (int i = 0; i < 6; ++i) ai |= uint64_t{b[2 + i]} << (8 * i);
    const uint16_t c0 = static_cast<uint16_t>(b[8] | b[9] << 8), c1 = static_cast<uint16_t>(b[10] | b[11] << 8);
    uint8_t c[4][3];
    const auto rgb = [](uint16_t v, uint8_t* o) {
        o[0] = static_cast<uint8_t>((v >> 11) * 255 / 31);
        o[1] = static_cast<uint8_t>(((v >> 5) & 63) * 255 / 63);
        o[2] = static_cast<uint8_t>((v & 31) * 255 / 31);
    };
    rgb(c0, c[0]);
    rgb(c1, c[1]);
    for (int k = 0; k < 3; ++k) {  // BC3 colour always uses the four-colour mode
        c[2][k] = static_cast<uint8_t>((2 * c[0][k] + c[1][k]) / 3);
        c[3][k] = static_cast<uint8_t>((c[0][k] + 2 * c[1][k]) / 3);
    }
    const uint32_t ci = b[12] | b[13] << 8 | b[14] << 16 | static_cast<uint32_t>(b[15]) << 24;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const int i = y * 4 + x;
            uint8_t* p = out + y * pitch + x * 4;
            const uint8_t* col = c[(ci >> (2 * i)) & 3];
            p[0] = col[0], p[1] = col[1], p[2] = col[2];
            p[3] = a[(ai >> (3 * i)) & 7];
        }
    }
}

} // namespace texture_blocks
