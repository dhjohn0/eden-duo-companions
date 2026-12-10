// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_icons.h"
#include "sw_text.h"

namespace eevee {
struct DetailsText {
    std::vector<std::string> species, moves, natures, types;
    std::vector<uint8_t> personal;
};

inline std::vector<uint8_t> ReadDetailsFile(const EdenDsmodHostApi& host, const char* path) {
    if (!host.read_romfs)
        return {};
    const auto size = host.read_romfs(host.userdata, path, 0, nullptr, 0);
    if (!size || size > 128 * 1024)
        return {};
    std::vector<uint8_t> bytes(size);
    if (host.read_romfs(host.userdata, path, 0, bytes.data(), bytes.size()) != bytes.size())
        return {};
    return bytes;
}

inline void LoadDetailsText(const EdenDsmodHostApi& host, DetailsText& data) {
    const auto read_text = [&](const char* path, std::vector<std::string>& out) {
        if (!out.empty())
            return;
        const auto bytes = ReadDetailsFile(host, path);
        if (!bytes.empty())
            sw_text::ReadDat(bytes.data(), bytes.size(), out);
    };
    read_text("romfs:/bin/message/English/common/monsname.dat", data.species);
    read_text("romfs:/bin/message/English/common/wazaname.dat", data.moves);
    read_text("romfs:/bin/message/English/common/seikaku.dat", data.natures);
    read_text("romfs:/bin/message/English/common/typename.dat", data.types);
    if (data.personal.empty())
        data.personal = ReadDetailsFile(host, "romfs:/bin/pokelib/personal/personal_total.bin");
}

inline const char* NameAt(const std::vector<std::string>& table, unsigned index,
                          const char* fallback = "-") {
    return index < table.size() && !table[index].empty() ? table[index].c_str() : fallback;
}

inline std::array<unsigned, 2> SpeciesTypes(std::span<const uint8_t> personal, unsigned species,
                                            unsigned form) {
    constexpr unsigned stride = 0x54;
    size_t row = size_t(species) * stride;
    if (!Contains(personal, row, stride))
        return {255, 255};
    const auto form_index = ReadLittleEndian<uint16_t>(personal, row + 0x1C);
    if (form && form_index && form < personal[row + 0x20]) {
        const size_t alternate = (size_t(form_index) + form - 1) * stride;
        if (Contains(personal, alternate, stride))
            row = alternate;
    }
    return {personal[row + 6], personal[row + 7]};
}

inline constexpr const char* GenderIcon(unsigned gender) {
    switch (gender) {
    case 0: return "romfs:/bin/app/status/bin/status_info_00.arc#timg/__Combined.bntx#icon_osu_00^u";
    case 1: return "romfs:/bin/app/status/bin/status_info_00.arc#timg/__Combined.bntx#icon_mesu_00^u";
    default: return "";
    }
}
} // namespace eevee
