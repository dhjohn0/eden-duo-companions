// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_icons.h"
#include "sw_text.h"

namespace eevee {
struct DetailsText {
    std::vector<std::string> species, moves, move_descriptions, natures, types;
    std::vector<uint8_t> personal, move_data;
};

inline std::vector<uint8_t> ReadDetailsFile(const EdenDsmodHostApi& host, const char* path,
                                            size_t max_size = 128 * 1024) {
    if (!host.read_romfs)
        return {};
    const auto size = host.read_romfs(host.userdata, path, 0, nullptr, 0);
    if (!size || size > max_size)
        return {};
    std::vector<uint8_t> bytes(size);
    if (host.read_romfs(host.userdata, path, 0, bytes.data(), bytes.size()) != bytes.size())
        return {};
    return bytes;
}

inline void LoadDetailsText(const EdenDsmodHostApi& host, DetailsText& data) {
    const auto read_text = [&](const char* path, std::vector<std::string>& out,
                               size_t max_size = 128 * 1024) {
        if (!out.empty())
            return;
        const auto bytes = ReadDetailsFile(host, path, max_size);
        if (!bytes.empty())
            sw_text::ReadDat(bytes.data(), bytes.size(), out);
    };
    read_text("romfs:/bin/message/English/common/monsname.dat", data.species);
    read_text("romfs:/bin/message/English/common/wazaname.dat", data.moves);
    if (data.move_descriptions.empty()) {
        read_text("romfs:/bin/message/English/common/wazainfo.dat", data.move_descriptions, 256 * 1024);
        for (auto& description : data.move_descriptions) {
            // The game stores layout breaks; let the companion wrap to its own width.
            for (size_t pos = 0; (pos = description.find("\\n", pos)) != std::string::npos; ++pos)
                description.replace(pos, 2, " ");
        }
    }
    read_text("romfs:/bin/message/English/common/seikaku.dat", data.natures);
    read_text("romfs:/bin/message/English/common/typename.dat", data.types);
    if (data.personal.empty())
        data.personal = ReadDetailsFile(host, "romfs:/bin/pokelib/personal/personal_total.bin");
    if (data.move_data.empty())
        data.move_data = ReadDetailsFile(host, "romfs:/bin/pokelib/waza/waza_data.bin");
}

inline std::span<const uint8_t> MoveData(std::span<const uint8_t> table, unsigned move) {
    // BinLinker stores a count followed by an offset for each entry and an end offset.
    if (!Contains(table, 0, 4))
        return {};
    const auto count = ReadLittleEndian<uint16_t>(table, 2);
    const size_t offset = 4 + size_t(move) * 4;
    if (!move || move >= count || !Contains(table, offset, 8))
        return {};
    const auto begin = ReadLittleEndian<uint32_t>(table, offset);
    const auto end = ReadLittleEndian<uint32_t>(table, offset + 4);
    if (begin < 4 + (size_t(count) + 1) * 4 || end > table.size() || end < begin || end - begin < 6)
        return {};
    return table.subspan(begin, end - begin);
}

inline const char* NameAt(const std::vector<std::string>& table, unsigned index,
                          const char* fallback = "-") {
    return index < table.size() && !table[index].empty() ? table[index].c_str() : fallback;
}

inline std::span<const uint8_t> PersonalEntry(std::span<const uint8_t> personal, unsigned species,
                                               unsigned form) {
    constexpr unsigned stride = 0x54;
    size_t row = size_t(species) * stride;
    if (!Contains(personal, row, stride))
        return {};
    const auto form_index = ReadLittleEndian<uint16_t>(personal, row + 0x1C);
    if (form && form_index && form < personal[row + 0x20]) {
        const size_t alternate = (size_t(form_index) + form - 1) * stride;
        if (Contains(personal, alternate, stride))
            row = alternate;
    }
    return personal.subspan(row, stride);
}

inline std::array<unsigned, 2> SpeciesTypes(std::span<const uint8_t> personal, unsigned species,
                                            unsigned form) {
    const auto entry = PersonalEntry(personal, species, form);
    return entry.empty() ? std::array<unsigned, 2>{255, 255} :
                           std::array<unsigned, 2>{entry[6], entry[7]};
}

inline bool CanLearnTm(std::span<const uint8_t> personal, unsigned species, unsigned form, unsigned tm) {
    const auto entry = PersonalEntry(personal, species, form);
    return !entry.empty() && tm < 60 && (entry[0x28 + tm / 8] & (1u << (tm % 8)));
}

} // namespace eevee
