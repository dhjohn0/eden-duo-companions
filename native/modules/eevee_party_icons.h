// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/mods/dsmod_module_extensions.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace eevee {
constexpr char IconArchive[] = "romfs:/bin/app/icon_pokemon/dummy.arc#timg/__Combined.bntx";
constexpr std::string_view IconKeyPrefix = "module:eevee:";
constexpr std::string_view BallKeyPrefix = "module:eevee-ball:";
constexpr char BallArchive[] = "romfs:/bin/app/icon_item/itemdummy.arc#timg/__Combined.bntx";
constexpr std::string_view TexturePrefix = "poke_icon_";
constexpr std::string_view TextureSuffix = "_n^j";
constexpr unsigned CardSpriteWidth = 52;
constexpr unsigned CardSpriteHeight = 44;

template <typename T>
T ReadLittleEndian(std::span<const uint8_t> data, size_t offset) {
    // The companion targets and the game texture are little-endian.
    T value{};
    if (offset <= data.size() && sizeof(T) <= data.size() - offset)
        std::memcpy(&value, data.data() + offset, sizeof(T));
    return value;
}

inline bool Contains(std::span<const uint8_t> data, uint64_t offset, uint64_t size) {
    return offset <= data.size() && size <= data.size() - offset;
}

inline int IconRank(std::string_view request, std::string_view name) {
    if (!name.starts_with(TexturePrefix) || !name.ends_with(TextureSuffix) ||
        name.size() != TexturePrefix.size() + 7 + TextureSuffix.size())
        return -1;
    const auto variant = name.substr(TexturePrefix.size(), 7);
    if (variant.substr(0, 4) != request.substr(0, 4))
        return -1;
    const auto form = variant.substr(4, 2);
    const bool same_form = form == request.substr(4, 2);
    if (!same_form && form != "00")
        return -1;
    const char gender = variant[6];
    const int gender_rank = gender == request[6] ? 3 : gender == 's' ? 2 : gender == 'n' ? 1 : 0;
    return (same_form ? 4 : 0) + gender_rank;
}

inline uint64_t FindIconTexture(std::span<const uint8_t> data, std::string_view request, bool party_sprite) {
    if ((party_sprite && request.size() != 7) || !Contains(data, 0, 0x30) ||
        std::memcmp(data.data(), "BNTX", 4) != 0)
        return 0;

    const auto count = ReadLittleEndian<uint32_t>(data, 0x24);
    const auto table = ReadLittleEndian<uint64_t>(data, 0x28);
    if (count > 4096 || !Contains(data, table, uint64_t(count) * 8))
        return 0;

    uint64_t selected{};
    int best_rank = -1;
    for (unsigned i = 0; i < count; ++i) {
        const auto entry = ReadLittleEndian<uint64_t>(data, table + i * 8);
        if (!Contains(data, entry, 0x78) || std::memcmp(data.data() + entry, "BRTI", 4) != 0)
            continue;
        const auto name = ReadLittleEndian<uint64_t>(data, entry + 0x60);
        if (!Contains(data, name, 2))
            continue;
        const auto length = ReadLittleEndian<uint16_t>(data, name);
        if (!Contains(data, name + 2, length))
            continue;
        const std::string_view texture(reinterpret_cast<const char*>(data.data() + name + 2), length);
        const int rank = party_sprite ? IconRank(request, texture) : texture == request ? 0 : -1;
        if (rank > best_rank) {
            selected = entry;
            best_rank = rank;
        }
    }
    return selected;
}

inline bool DecodeIcon(std::span<const uint8_t> data, std::string_view request,
                       void* receiver, EdenDsmodImageSink sink, bool party_sprite = true) {
    const auto selected = FindIconTexture(data, request, party_sprite);
    if (!selected)
        return false;

    // Both icon archives use RGB5A1 in Tegra block-linear order.
    const unsigned width = party_sprite ? 68u : 32u;
    const unsigned height = party_sprite ? 56u : 32u;
    if (ReadLittleEndian<uint16_t>(data, selected + 0x12) != 0 ||
        ReadLittleEndian<uint32_t>(data, selected + 0x1C) != 0x0501 ||
        ReadLittleEndian<uint32_t>(data, selected + 0x24) != width ||
        ReadLittleEndian<uint32_t>(data, selected + 0x28) != height)
        return false;

    const unsigned block_height = 1u << (ReadLittleEndian<uint32_t>(data, selected + 0x34) & 7);
    const auto mip_table = ReadLittleEndian<uint64_t>(data, selected + 0x70);
    if (!Contains(data, mip_table, 8))
        return false;
    const auto mip = ReadLittleEndian<uint64_t>(data, mip_table);
    const auto size = ReadLittleEndian<uint32_t>(data, selected + 0x50);
    if (!Contains(data, mip, size))
        return false;

    const auto source = data.subspan(mip, size);
    const unsigned gobs_per_row = (width * 2 + 63) / 64;
    const unsigned gob_block_size = 512 * block_height;
    std::array<uint8_t, 68 * 56 * 4> rgba{};
    unsigned left = width, top = height, right = 0, bottom = 0;
    const auto expand = [](unsigned channel) {
        const unsigned value = channel & 31;
        return uint8_t((value << 3) | (value >> 2));
    };
    for (unsigned y = 0; y < height; ++y) {
        const unsigned row = (y / (8 * block_height)) * gob_block_size * gobs_per_row +
                             ((y / 8) % block_height) * 512 + ((y % 8) / 2) * 64 +
                             (y % 2) * 16;
        for (unsigned x = 0; x < width; ++x) {
            const unsigned byte_x = 2 * x;
            const unsigned offset = row + (byte_x / 64) * gob_block_size +
                                    ((byte_x % 64) / 32) * 256 +
                                    ((byte_x % 32) / 16) * 32 + byte_x % 16;
            if (!Contains(source, offset, 2))
                return false;
            const auto pixel = ReadLittleEndian<uint16_t>(source, offset);
            auto* out = rgba.data() + 4 * (y * width + x);
            out[0] = expand(pixel);
            out[1] = expand(pixel >> 5);
            out[2] = expand(pixel >> 10);
            if (pixel & 0x8000) {
                out[3] = 255;
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x + 1);
                bottom = std::max(bottom, y + 1);
            }
        }
    }
    if (!party_sprite) {
        sink(receiver, width, height, rgba.data(), width * height * 4);
        return true;
    }
    if (left >= right || top >= bottom)
        return false;

    // Center the visible pixels. Keep their original scale unless the sprite is
    // too large for the card, then fit its whole silhouette without distortion.
    const unsigned source_width = right - left, source_height = bottom - top;
    unsigned draw_width = source_width, draw_height = source_height;
    if (source_width > CardSpriteWidth || source_height > CardSpriteHeight) {
        if (source_width * CardSpriteHeight > source_height * CardSpriteWidth) {
            draw_width = CardSpriteWidth;
            draw_height = std::max(1u, source_height * CardSpriteWidth / source_width);
        } else {
            draw_height = CardSpriteHeight;
            draw_width = std::max(1u, source_width * CardSpriteHeight / source_height);
        }
    }
    const unsigned x_pad = (CardSpriteWidth - draw_width) / 2;
    const unsigned y_pad = (CardSpriteHeight - draw_height) / 2;
    std::array<uint8_t, CardSpriteWidth * CardSpriteHeight * 4> card{};
    for (unsigned y = 0; y < draw_height; ++y) {
        const unsigned source_y = top + (y * source_height + source_height / 2) / draw_height;
        for (unsigned x = 0; x < draw_width; ++x) {
            const unsigned source_x = left + (x * source_width + source_width / 2) / draw_width;
            const auto* pixel = rgba.data() + 4 * (source_y * width + source_x);
            auto* out = card.data() + 4 * ((y + y_pad) * CardSpriteWidth + x + x_pad);
            std::memcpy(out, pixel, 4);
        }
    }
    sink(receiver, CardSpriteWidth, CardSpriteHeight, card.data(), card.size());
    return true;
}

inline EdenDsmodBool LoadIcon(void*, const EdenDsmodHostApi* host, const char* key,
                             void* receiver, EdenDsmodImageSink sink) {
    if (!key || !sink || !host->read_romfs)
        return false;
    const std::string_view image_key(key);
    const bool party_sprite = image_key.starts_with(IconKeyPrefix);
    if (!party_sprite && !image_key.starts_with(BallKeyPrefix))
        return false;
    const auto request = image_key.substr(party_sprite ? IconKeyPrefix.size() : BallKeyPrefix.size());
    const char* archive = party_sprite ? IconArchive : BallArchive;
    const auto size = host->read_romfs(host->userdata, archive, 0, nullptr, 0);
    if (!size || size > 4 * 1024 * 1024)
        return false;
    try {
        // Keep the archive bytes only for this decode. The host receives one RGBA sprite.
        std::vector<uint8_t> texture(size);
        return host->read_romfs(host->userdata, archive, 0, texture.data(), texture.size()) ==
                   texture.size() &&
               DecodeIcon(texture, request, receiver, sink, party_sprite);
    } catch (...) {
        return false;
    }
}
} // namespace eevee
