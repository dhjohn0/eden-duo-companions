// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/mods/dsmod_module_abi.h"
#include "core/mods/dsmod_module_extensions.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <new>
#include <span>
#include <string_view>

namespace {
// LGPE uses six indices into its Pokémon storage, followed by the partner index and storage count.
// Layout reference: PKHeX's BelugaBlockIndex, PokeListHeader, PB7 and PokeCrypto.
constexpr unsigned PartyOffset = 0x5A00;
constexpr unsigned StorageOffset = 0x5C00;
constexpr unsigned RecordSize = 260;
constexpr unsigned StoredSize = 232;
constexpr unsigned BlockSize = 56;
constexpr unsigned Capacity = 1000;
constexpr unsigned Empty = 1001;
constexpr char SaveFile[] = "savedata.bin";
constexpr std::string_view Build = "5831EC64D6B696FD";
using Record = std::array<uint8_t, RecordSize>;
using Clock = std::chrono::steady_clock;

struct Member {
    std::array<char, 49> name{};
    std::array<char, 48> details{};
};

struct State {
    EdenDsmodHostSaveApi save{};
    Clock::time_point next_read{};
    std::array<uint8_t, StorageOffset - PartyOffset + Capacity * RecordSize> data{};
    std::array<Member, 6> party{};
    bool ready{};
    bool logged{};
};

unsigned Read16(const uint8_t* p) {
    return p[0] | (unsigned(p[1]) << 8);
}

void XorWords(std::span<uint8_t> bytes, uint32_t seed) {
    for (size_t i = 0; i < bytes.size(); i += 2) {
        seed = seed * 0x41C64E6D + 0x6073;
        bytes[i] ^= uint8_t(seed >> 16);
        bytes[i + 1] ^= uint8_t(seed >> 24);
    }
}

Record DecodeRecord(const uint8_t* bytes) {
    // Each row maps a logical block to its position in the encrypted record.
    constexpr std::array<std::string_view, 24> blocks{
        "0123", "0132", "0213", "0312", "0231", "0321", "1023", "1032",
        "2013", "3012", "2031", "3021", "1203", "1302", "2103", "3102",
        "2301", "3201", "1230", "1320", "2130", "3120", "2310", "3210",
    };
    const uint32_t seed = Read16(bytes) | (uint32_t(Read16(bytes + 2)) << 16);
    Record decrypted{};
    std::copy_n(bytes, RecordSize, decrypted.begin());
    XorWords(std::span{decrypted}.subspan(8, StoredSize - 8), seed);
    XorWords(std::span{decrypted}.subspan(StoredSize), seed);
    Record result = decrypted;
    const auto order = blocks[((seed >> 13) & 31) % blocks.size()];
    for (unsigned block = 0; block < order.size(); ++block) {
        std::copy_n(decrypted.begin() + 8 + BlockSize * (order[block] - '0'), BlockSize,
                    result.begin() + 8 + BlockSize * block);
    }
    return result;
}

void ReadNickname(const uint8_t* bytes, char* out) {
    for (unsigned i = 0; i < 12; ++i) {
        unsigned cp = Read16(bytes + i * 2);
        if (cp == 0 || cp == 0xFFFF)
            break;
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < 12) {
            const unsigned low = Read16(bytes + (i + 1) * 2);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        if (cp < 0x20 || (cp >= 0xD800 && cp <= 0xDFFF))
            cp = 0xFFFD;
        if (cp >= 0x10000) {
            *out++ = char(0xF0 | (cp >> 18));
            *out++ = char(0x80 | ((cp >> 12) & 63));
        } else if (cp >= 0x800) {
            *out++ = char(0xE0 | (cp >> 12));
        }
        if (cp >= 0x800)
            *out++ = char(0x80 | ((cp >> 6) & 63));
        else if (cp >= 0x80)
            *out++ = char(0xC0 | (cp >> 6));
        *out++ = cp < 0x80 ? char(cp) : char(0x80 | (cp & 63));
    }
    *out = '\0';
}

bool ReadParty(State& state) {
    const auto& save = state.save;
    if (!save.read_save_file ||
        save.read_save_file(save.userdata, SaveFile, PartyOffset, state.data.data(),
                            state.data.size()) != state.data.size())
        return false;

    const unsigned partner = Read16(state.data.data() + 12);
    const unsigned stored = Read16(state.data.data() + 14);
    if (stored > Capacity)
        return false;

    std::array<Member, 6> party{};
    std::array<bool, Capacity> seen{};
    for (unsigned slot = 0; slot < party.size(); ++slot) {
        const unsigned index = Read16(state.data.data() + slot * 2);
        auto& member = party[slot];
        if (index == Empty) {
            std::snprintf(member.name.data(), member.name.size(), "Empty slot");
            continue;
        }
        if (index >= stored || seen[index])
            return false;
        seen[index] = true;

        const auto record = DecodeRecord(state.data.data() + StorageOffset - PartyOffset +
                                         RecordSize * index);
        uint16_t checksum = 0;
        for (unsigned i = 8; i < StoredSize; i += 2)
            checksum += Read16(record.data() + i);
        const unsigned species = Read16(record.data() + 8);
        const unsigned level = record[0xEC];
        const unsigned hp = Read16(record.data() + 0xF0);
        const unsigned max_hp = Read16(record.data() + 0xF2);
        if (checksum != Read16(record.data() + 6) || species == 0 || level < 1 || level > 100 ||
            max_hp == 0 || hp > max_hp)
            return false;

        ReadNickname(record.data() + 0x40, member.name.data());
        if (!member.name[0])
            std::snprintf(member.name.data(), member.name.size(), "Pokemon #%03u", species);
        std::snprintf(member.details.data(), member.details.size(), "Lv. %u   HP %u/%u%s",
                      level, hp, max_hp, index == partner ? "   Partner" : "");
    }
    state.party = party;
    return true;
}

void Sample(void* instance, const EdenDsmodHostApi* host) {
    auto& state = *static_cast<State*>(instance);
    const auto now = Clock::now();
    if (now >= state.next_read) {
        state.next_read = now + std::chrono::seconds(1);
        state.ready = ReadParty(state);
        if (state.ready && !state.logged) {
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: loaded saved party");
            state.logged = true;
        }
    }
    if (!state.ready)
        return;
    host->publish_i64(host->userdata, "party_ready", 1);
    for (unsigned slot = 0; slot < state.party.size(); ++slot) {
        char key[32];
        const auto& member = state.party[slot];
        std::snprintf(key, sizeof(key), "party_name_%u", slot);
        host->publish_text(host->userdata, key, member.name.data());
        std::snprintf(key, sizeof(key), "party_details_%u", slot);
        host->publish_text(host->userdata, key, member.details.data());
    }
}

const EdenDsmodModuleApi Module{
    EDEN_DSMOD_MODULE_ABI_VERSION, sizeof(EdenDsmodModuleApi), 0, EDEN_DSMOD_MODULE_ABI_HASH,
    0x0100187003A36000, "Eevee party reader", 0,
    [](const char* build) -> EdenDsmodBool { return build && std::string_view(build).starts_with(Build); },
    [](const EdenDsmodHostApi*, const char*) -> void* { return new (std::nothrow) State{}; },
    [](void* instance) { delete static_cast<State*>(instance); },
    Sample,
    [](void*, const EdenDsmodHostApi*) {},
};

const EdenDsmodModuleSaveExtensions SaveExtension{
    EDEN_DSMOD_SAVE_EXT_VERSION, sizeof(EdenDsmodModuleSaveExtensions), EDEN_DSMOD_SAVE_EXT_HASH,
    [](void* instance, const EdenDsmodHostSaveApi* host) {
        static_cast<State*>(instance)->save = *host;
    },
};
} // namespace

extern "C" __attribute__((visibility("default"))) const EdenDsmodModuleApi*
eden_dsmod_get_module(uint32_t version, uint64_t hash) {
    return version == Module.abi_version && hash == Module.abi_hash ? &Module : nullptr;
}

extern "C" __attribute__((visibility("default"))) const EdenDsmodModuleSaveExtensions*
eden_dsmod_get_save_extensions(uint32_t version, uint64_t hash) {
    return version == SaveExtension.version && hash == SaveExtension.abi_hash ? &SaveExtension : nullptr;
}

