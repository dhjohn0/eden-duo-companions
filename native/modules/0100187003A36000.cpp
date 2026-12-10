// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/mods/dsmod_module_abi.h"

#include "eevee_party_details.h"
#include "eevee_details_style.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <mutex>
#include <new>
#include <span>
#include <string_view>

namespace {
// Eevee's virtual Party::GetMember looks up the slot in the game's live Pokémon
// storage. The base Party object contains allocated placeholder Pokémon.
constexpr uint64_t GameStateGot = 0x15FAD08;
constexpr uint64_t PlayerDataOffset = 0x98;
constexpr uint64_t PlayerStorageOwnerOffset = 0x58;
constexpr uint64_t StorageOffset = 0xB0;
constexpr uint64_t StorageHeaderOffset = 0x3F7F8;
constexpr uint64_t PartyIndicesOffset = 0x54;
constexpr uint64_t StorageMembersOffset = 0x3F800;
constexpr uint64_t MemberAccessorOffset = 0x98;
constexpr unsigned StorageCapacity = 1000;
constexpr unsigned EmptySlot = 1001;
constexpr unsigned RecordSize = 260;
constexpr unsigned StoredSize = 232;
constexpr unsigned BlockSize = 56;
constexpr std::array<std::string_view, 2> Builds{"0A3F0D21E67DAD80", "5831EC64D6B696FD"};
using Record = std::array<uint8_t, RecordSize>;
using Clock = std::chrono::steady_clock;

struct Member {
    uint64_t address{};
    std::array<char, 49> name{};
    std::array<char, 48> details{};
    std::array<char, 24> icon{};
    std::array<unsigned, 4> moves{}, move_pp{}, move_pp_ups{};
    unsigned combat_power{};
    std::array<unsigned, 5> stats{};
    uint32_t trainer_id{};
    unsigned species{}, form{}, gender{}, level{}, ball{}, nature{};
    unsigned hp{};
    unsigned max_hp{};
};

enum class Popup { Closed, Menu, Details };

struct State {
    Clock::time_point next_read{};
    std::array<Member, 6> party{};
    bool ready{};
    bool logged{};
    Popup popup{Popup::Closed};
    uint64_t selected{};
    int64_t details_tab{};
    int64_t detail_move{-1};
    bool show_swap_hint{};
    eevee::DetailsText detail_text;
    Clock::time_point next_text_read{};
    std::mutex font_mutex;
    pla::Font font;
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

Record DecodeRecord(Record decrypted, bool encrypted) {
    // Each row maps a logical block to its position in the encrypted record.
    constexpr std::array<std::string_view, 24> blocks{
        "0123", "0132", "0213", "0312", "0231", "0321", "1023", "1032",
        "2013", "3012", "2031", "3021", "1203", "1302", "2103", "3102",
        "2301", "3201", "1230", "1320", "2130", "3120", "2310", "3210",
    };
    const uint32_t seed = Read16(decrypted.data()) |
                          (uint32_t(Read16(decrypted.data() + 2)) << 16);
    if (encrypted) {
        XorWords(std::span{decrypted}.subspan(8, StoredSize - 8), seed);
        XorWords(std::span{decrypted}.subspan(StoredSize), seed);
    }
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

// The Android and Linux module targets and the guest are little-endian.
uint64_t ReadPointer(const EdenDsmodHostApi& host, uint64_t address) {
    uint64_t value{};
    if (!address || !host.read_memory(host.userdata, address, &value, sizeof(value)))
        return 0;
    return value;
}

uint64_t ResolveStorage(const EdenDsmodHostApi& host) {
    const auto got = ReadPointer(host, host.main_base + GameStateGot);
    const auto game = ReadPointer(host, got);
    if (!game)
        return 0;
    const auto player = ReadPointer(host, game + PlayerDataOffset);
    const auto owner = player ? ReadPointer(host, player + PlayerStorageOwnerOffset) : 0;
    return owner ? ReadPointer(host, owner + StorageOffset) : 0;
}

// Six party slots, the partner's storage index, then the number of stored Pokémon.
using PartyIndices = std::array<uint16_t, 8>;

struct AccessorData {
    uint64_t calc;
    uint64_t core;
    uint8_t encrypted;
};

bool ReadMember(const EdenDsmodHostApi& host, uint64_t member, Record& record) {
    if (!member)
        return false;
    const auto accessor = ReadPointer(host, member + MemberAccessorOffset);
    AccessorData data{};
    AccessorData check{};
    Record raw{};
    if (!accessor || !host.read_memory(host.userdata, accessor + 8, &data, offsetof(AccessorData, encrypted) + 1) ||
        !data.calc || !data.core || data.encrypted > 1 ||
        !host.read_memory(host.userdata, data.core, raw.data(), StoredSize) ||
        !host.read_memory(host.userdata, data.calc, raw.data() + StoredSize,
                          RecordSize - StoredSize) ||
        !host.read_memory(host.userdata, accessor + 8, &check, offsetof(AccessorData, encrypted) + 1) ||
        data.core != check.core || data.calc != check.calc || data.encrypted != check.encrypted)
        return false;
    record = DecodeRecord(raw, data.encrypted != 0);
    return true;
}

bool ReadParty(State& state, const EdenDsmodHostApi& host) {
    const auto storage = ResolveStorage(host);
    const auto header = storage ? ReadPointer(host, storage + StorageHeaderOffset) : 0;
    PartyIndices indices{};
    if (!header ||
        !host.read_memory(host.userdata, header + PartyIndicesOffset, indices.data(),
                          sizeof(indices)) ||
        indices.back() > StorageCapacity)
        return false;

    std::array<Member, 6> party{};
    bool has_member = false;
    for (unsigned slot = 0; slot < party.size(); ++slot) {
        auto& member = party[slot];
        const unsigned index = indices[slot];
        if (index == EmptySlot) {
            std::snprintf(member.name.data(), member.name.size(), "Empty slot");
            continue;
        }
        if (index >= indices.back())
            return false;

        const auto pokemon = ReadPointer(host, storage + StorageMembersOffset +
                                               index * sizeof(uint64_t));
        Record record{};
        if (!ReadMember(host, pokemon, record))
            return false;
        uint16_t checksum = 0;
        for (unsigned i = 8; i < StoredSize; i += 2)
            checksum += Read16(record.data() + i);
        const unsigned species = Read16(record.data() + 8);
        if (checksum != Read16(record.data() + 6) || species == 0)
            return false;
        has_member = true;
        const unsigned level = record[0xEC];
        const unsigned hp = Read16(record.data() + 0xF0);
        const unsigned max_hp = Read16(record.data() + 0xF2);
        if (level < 1 || level > 100 || max_hp == 0 || hp > max_hp)
            return false;

        member.address = pokemon;
        member.hp = hp;
        member.max_hp = max_hp;
        member.species = species;
        member.form = record[0x1D] >> 3;
        member.gender = (record[0x1D] >> 1) & 3;
        member.level = level;
        member.nature = record[0x1C];
        member.ball = record[0xDC];
        member.trainer_id = eevee::ReadLittleEndian<uint32_t>(record, 0x0C) % 1000000;
        member.combat_power = Read16(record.data() + 0xFE);
        for (size_t i = 0; i < member.moves.size(); ++i) {
            member.moves[i] = Read16(record.data() + 0x5A + i * 2);
            member.move_pp[i] = record[0x62 + i];
            member.move_pp_ups[i] = record[0x66 + i];
        }
        for (size_t i = 0; i < member.stats.size(); ++i)
            member.stats[i] = Read16(record.data() + 0xF4 + i * 2);
        std::snprintf(member.icon.data(), member.icon.size(), "module:eevee:%03u_%02u%c",
                      species, member.form, "mfns"[member.gender]);
        ReadNickname(record.data() + 0x40, member.name.data());
        if (!member.name[0])
            std::snprintf(member.name.data(), member.name.size(), "Pokemon #%03u", species);
        std::snprintf(member.details.data(), member.details.size(), "Lv. %u   HP %u/%u",
                      level, hp, max_hp);
    }
    PartyIndices check{};
    if (!has_member || storage != ResolveStorage(host) ||
        header != ReadPointer(host, storage + StorageHeaderOffset) ||
        !host.read_memory(host.userdata, header + PartyIndicesOffset, check.data(), sizeof(check)) ||
        indices != check)
        return false;
    state.party = party;
    return true;
}

const Member* SelectedMember(const State& state) {
    if (!state.selected)
        return nullptr;
    const auto found = std::ranges::find(state.party, state.selected, &Member::address);
    return found == state.party.end() ? nullptr : &*found;
}

EdenDsmodBool PartyAction(void* instance, const char* action, int64_t slot) {
    if (!action)
        return false;
    auto& state = *static_cast<State*>(instance);
    const std::string_view name(action);
    if (name == "party_close") {
        state.popup = Popup::Closed;
        state.selected = 0;
        return true;
    }
    if (name == "party_leave_details" && state.popup == Popup::Details && slot >= 1 && slot <= 6) {
        state.popup = Popup::Closed;
        state.selected = 0;
        state.details_tab = slot;
        return true;
    }
    if (!state.ready)
        return false;
    if (name == "party_menu" && slot >= 0 && static_cast<size_t>(slot) < state.party.size()) {
        const auto& member = state.party[static_cast<size_t>(slot)];
        if (!member.address)
            return false;
        state.selected = member.address;
        state.popup = Popup::Menu;
        return true;
    }
    if (name == "party_show_details" && state.popup == Popup::Menu && SelectedMember(state)) {
        state.popup = Popup::Details;
        state.detail_move = -1;
        state.show_swap_hint = false;
        return true;
    }
    if (state.popup == Popup::Details) {
        const auto* member = SelectedMember(state);
        if (member && name == "party_inspect_move" && slot >= 0 &&
            static_cast<size_t>(slot) < member->moves.size() && member->moves[slot]) {
            state.detail_move = state.detail_move == slot ? -1 : slot;
            state.show_swap_hint = false;
            return true;
        }
        if (name == "party_move_swap_hint" && state.detail_move >= 0) {
            state.show_swap_hint = !state.show_swap_hint;
            return true;
        }
        if (name == "party_show_stats") {
            state.detail_move = -1;
            state.show_swap_hint = false;
            return true;
        }
    }
    return false;
}

void PublishPopup(State& state, const EdenDsmodHostApi& host) {
    if (state.popup == Popup::Closed)
        return;
    const auto* member = SelectedMember(state);
    if (!member) {
        if (state.popup == Popup::Details)
            state.details_tab = 1;
        state.popup = Popup::Closed;
        state.selected = 0;
        return;
    }
    const auto text = [&](const char* key, const char* value) {
        host.publish_text(host.userdata, key, value);
    };
    if (state.popup == Popup::Menu) {
        host.publish_i64(host.userdata, "party_popup_open", 1);
        host.publish_i64(host.userdata, "party_menu_open", 1);
        text("party_selected_name", member->name.data());
        return;
    }
    host.publish_i64(host.userdata, "party_details_open", 1);
    const auto now = Clock::now();
    if (now >= state.next_text_read) {
        state.next_text_read = now + std::chrono::seconds(1);
        try {
            eevee::LoadDetailsText(host, state.detail_text);
        } catch (...) {
            // Keep publishing numeric fields while a game text file is unavailable.
        }
    }
    const auto& names = state.detail_text;
    text("party_detail_species", eevee::NameAt(names.species, member->species, member->name.data()));
    text("party_detail_display_name", member->name.data());
    text("party_detail_sprite", member->icon.data());
    text("party_detail_nature", eevee::NameAt(names.natures, member->nature));
    constexpr std::array gender_keys{"party_detail_male", "party_detail_female",
                                     "party_detail_genderless"};
    host.publish_i64(host.userdata, gender_keys[std::min(member->gender, 2u)], 1);

    char value[64];
    std::snprintf(value, sizeof(value), "#%03u", member->species);
    text("party_detail_pokedex", value);
    std::snprintf(value, sizeof(value), "%06u", member->trainer_id);
    text("party_detail_id", value);
    std::snprintf(value, sizeof(value), "Lv. %u", member->level);
    text("party_detail_header_level", value);
    std::snprintf(value, sizeof(value), "%u / %u", member->hp, member->max_hp);
    text("party_detail_hp", value);
    std::snprintf(value, sizeof(value), "%03u/%03u", member->hp, member->max_hp);
    text("party_detail_chart_hp", value);
    host.publish_i64(host.userdata, "party_detail_hp_current", member->hp);
    host.publish_i64(host.userdata, "party_detail_hp_max", member->max_hp);
    std::snprintf(value, sizeof(value), "CP %u", member->combat_power);
    text("party_detail_cp", value);
    std::snprintf(value, sizeof(value), "module:eevee-stats:%u,%u,%u,%u,%u,%u",
                  member->max_hp, member->stats[0], member->stats[1], member->stats[2],
                  member->stats[4], member->stats[3]);
    text("party_detail_chart", value);

    const auto [first, second] = eevee::SpeciesTypes(names.personal, member->species, member->form);
    const auto publish_type = [&](unsigned type, const char* id, const char* label) {
        if (type >= 18)
            return;
        host.publish_i64(host.userdata, id, type + 1);
        text(label, eevee::NameAt(names.types, type));
        char icon[48];
        std::snprintf(icon, sizeof(icon), "%s_icon_%u", id, type);
        host.publish_i64(host.userdata, icon, 1);
    };
    publish_type(first, "party_detail_type_1", "party_detail_type_label_1");
    if (first != second)
        publish_type(second, "party_detail_type_2", "party_detail_type_label_2");

    if (member->ball && member->ball <= 16) {
        std::snprintf(value, sizeof(value), "module:eevee-ball:item_%04u^j", member->ball);
        text("party_detail_ball", value);
    }

    for (unsigned i = 0; i < member->moves.size(); ++i) {
        char key[48];
        std::snprintf(key, sizeof(key), "party_detail_move_%u", i);
        const auto move = member->moves[i];
        text(key, move ? eevee::NameAt(names.moves, move) : "-");
        if (move) {
            std::snprintf(key, sizeof(key), "party_detail_move_available_%u", i);
            host.publish_i64(host.userdata, key, 1);
        }
        const auto entry = eevee::MoveData(names.move_data, move);
        const unsigned type = entry.empty() || entry[0] >= 18 ? 0 : entry[0];
        std::snprintf(key, sizeof(key), "party_detail_move_row_%u", i);
        std::snprintf(value, sizeof(value), "%s%u", eevee::MoveRowPrefix.data(), type);
        text(key, value);
        std::snprintf(key, sizeof(key), "party_detail_pp_%u", i);
        if (move) {
            if (entry.empty() || !entry[5]) {
                std::snprintf(value, sizeof(value), "%u PP", member->move_pp[i]);
            } else {
                const auto max_pp = entry[5] * (5 + std::min(member->move_pp_ups[i], 3u)) / 5;
                std::snprintf(value, sizeof(value), "%u / %u", member->move_pp[i], max_pp);
            }
            text(key, value);
            if (!entry.empty() && entry[0] < 18) {
                std::snprintf(key, sizeof(key), "party_detail_move_%u_icon_%u", i,
                              static_cast<unsigned>(entry[0]));
                host.publish_i64(host.userdata, key, 1);
            }
        }
    }

    if (state.detail_move >= 0 && member->moves[state.detail_move]) {
        const auto index = static_cast<unsigned>(state.detail_move);
        const auto move = member->moves[index];
        const auto entry = eevee::MoveData(names.move_data, move);
        const unsigned type = entry.empty() || entry[0] >= 18 ? 0 : entry[0];
        host.publish_i64(host.userdata, "party_move_info_open", 1);
        char key[48];
        std::snprintf(key, sizeof(key), "party_move_info_%u", index);
        host.publish_i64(host.userdata, key, 1);
        if (state.show_swap_hint)
            host.publish_i64(host.userdata, "party_move_swap_hint_open", 1);
        std::snprintf(value, sizeof(value), "%s%u", eevee::MoveInfoPrefix.data(), type);
        text("party_move_info_panel", value);
        text("party_move_info_name", eevee::NameAt(names.moves, move));
        text("party_move_info_description",
             eevee::NameAt(names.move_descriptions, move, "Description unavailable"));
        if (!entry.empty() && entry[2] < 3) {
            std::snprintf(key, sizeof(key), "party_move_category_%u", static_cast<unsigned>(entry[2]));
            host.publish_i64(host.userdata, key, 1);
        }
        text("party_move_info_power", "-");
        text("party_move_info_accuracy", "-");
        if (!entry.empty() && entry[3]) {
            std::snprintf(value, sizeof(value), "%u", static_cast<unsigned>(entry[3]));
            text("party_move_info_power", value);
        }
        if (!entry.empty() && entry[4]) {
            std::snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(entry[4]));
            text("party_move_info_accuracy", value);
        }
    } else {
        state.detail_move = -1;
        state.show_swap_hint = false;
    }

    constexpr std::array keys{"party_detail_atk", "party_detail_def", "party_detail_speed",
                              "party_detail_sp_atk", "party_detail_sp_def"};
    for (unsigned i = 0; i < keys.size(); ++i) {
        std::snprintf(value, sizeof(value), "%03u", member->stats[i]);
        text(keys[i], value);

        // Nature indexes are ordered by boosted stat, then lowered stat.
        const unsigned raised = member->nature / keys.size(), lowered = member->nature % keys.size();
        if (raised != lowered && raised < keys.size() && (i == raised || i == lowered)) {
            char key[48];
            std::snprintf(key, sizeof(key), "%s_nature", keys[i]);
            host.publish_i64(host.userdata, key, 1);
            std::snprintf(key, sizeof(key), "%s_%s", keys[i], i == raised ? "raised" : "lowered");
            host.publish_i64(host.userdata, key, 1);
        }
    }
}

void Sample(void* instance, const EdenDsmodHostApi* host) {
    auto& state = *static_cast<State*>(instance);
    const auto now = Clock::now();
    if (now >= state.next_read) {
        state.next_read = now + std::chrono::milliseconds(100);
        state.ready = ReadParty(state, *host);
        if (state.ready && !state.logged) {
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: sampled live party");
            state.logged = true;
        }
    }
    host->publish_i64(host->userdata, "party_details_open", 0);
    host->publish_i64(host->userdata, "party_detail_tab", state.details_tab);
    state.details_tab = 0;
    if (!state.ready)
        return;
    host->publish_i64(host->userdata, "party_ready", 1);
    PublishPopup(state, *host);
    for (unsigned slot = 0; slot < state.party.size(); ++slot) {
        char key[32];
        const auto& member = state.party[slot];
        std::snprintf(key, sizeof(key), "party_name_%u", slot);
        host->publish_text(host->userdata, key, member.name.data());
        std::snprintf(key, sizeof(key), "party_details_%u", slot);
        host->publish_text(host->userdata, key, member.details.data());
        if (!member.max_hp)
            continue;
        std::snprintf(key, sizeof(key), "party_icon_%u", slot);
        host->publish_text(host->userdata, key, member.icon.data());
        std::snprintf(key, sizeof(key), "party_hp_%u", slot);
        host->publish_i64(host->userdata, key, member.hp);
        std::snprintf(key, sizeof(key), "party_max_hp_%u", slot);
        host->publish_i64(host->userdata, key, member.max_hp);
    }
}

EdenDsmodBool DecodeFont(void* instance, const uint8_t* bytes, size_t size, void* receiver,
                          EdenDsmodFontSink sink) {
    if (!instance || !bytes || !sink)
        return false;
    auto& state = *static_cast<State*>(instance);
    std::lock_guard lock(state.font_mutex);
    try {
        if (state.font.rgba.empty() && !pla::BuildFont({bytes, size}, state.font))
            return false;
        sink(receiver, 25, 32, state.font.glyphs.data(), state.font.glyphs.size());
        return true;
    } catch (...) {
        return false;
    }
}

EdenDsmodBool LoadImage(void* instance, const EdenDsmodHostApi* host, const char* key,
                        void* receiver, EdenDsmodImageSink sink) {
    if (!key || !sink)
        return false;
    const std::string_view source(key);
    try {
        if (source == "module:eevee-details:font") {
            auto& state = *static_cast<State*>(instance);
            std::lock_guard lock(state.font_mutex);
            if (state.font.rgba.empty())
                return false;
            sink(receiver, 1024, 1024, state.font.rgba.data(), state.font.rgba.size());
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee: loaded game font atlas");
            return true;
        }
        if (source == "module:eevee-folder-close") {
            const auto image = eevee::FolderCloseIcon();
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::FolderPrefix)) {
            const auto image = eevee::FolderTab(source.substr(eevee::FolderPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::DetailsPanelPrefix)) {
            const auto image = eevee::DetailsPanel(source.substr(eevee::DetailsPanelPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::MoveInfoPrefix)) {
            const auto image = eevee::MoveInfoPanel(source.substr(eevee::MoveInfoPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-category:0" || source == "module:eevee-category:1" ||
            source == "module:eevee-category:2") {
            const auto image = eevee::MoveCategoryIcon(static_cast<unsigned>(source.back() - '0'));
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::MoveRowPrefix)) {
            const auto image = eevee::DetailsMoveRow(source.substr(eevee::MoveRowPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-details:type-pill") {
            const auto image = eevee::RoundedDetailsMask(156, 50, 25.0f);
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-details:background" || source.starts_with(eevee::StatsPrefix)) {
            const auto image = source.starts_with(eevee::StatsPrefix)
                ? eevee::RenderStats(source.substr(eevee::StatsPrefix.size()))
                : eevee::DetailsBackground();
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        return eevee::LoadIcon(instance, host, key, receiver, sink);
    } catch (...) {
        return false;
    }
}

const EdenDsmodModuleApi Module{
    EDEN_DSMOD_MODULE_ABI_VERSION, sizeof(EdenDsmodModuleApi), 0, EDEN_DSMOD_MODULE_ABI_HASH,
    0x0100187003A36000, "Eevee party reader", EDEN_DSMOD_CAP_EXTENSIONS | EDEN_DSMOD_CAP_ROMFS_READ,
    [](const char* build) -> EdenDsmodBool {
        return build && std::ranges::any_of(Builds, [build](std::string_view id) {
            return std::string_view(build).starts_with(id);
        });
    },
    [](const EdenDsmodHostApi*, const char*) -> void* { return new (std::nothrow) State{}; },
    [](void* instance) { delete static_cast<State*>(instance); },
    Sample,
    [](void*, const EdenDsmodHostApi*) {},
};

const EdenDsmodModuleExtensions Extensions{
    EDEN_DSMOD_EXT_VERSION, sizeof(EdenDsmodModuleExtensions), EDEN_DSMOD_EXT_HASH,
    [](void*, const EdenDsmodHostExtensions*) {}, PartyAction, LoadImage,
};

const EdenDsmodFontExtensions Fonts{
    EDEN_DSMOD_FONT_EXT_VERSION, sizeof(EdenDsmodFontExtensions), EDEN_DSMOD_FONT_EXT_HASH,
    DecodeFont,
};

} // namespace

extern "C" __attribute__((visibility("default"))) const EdenDsmodModuleApi*
eden_dsmod_get_module(uint32_t version, uint64_t hash) {
    return version == Module.abi_version && hash == Module.abi_hash ? &Module : nullptr;
}

extern "C" __attribute__((visibility("default"))) const EdenDsmodModuleExtensions*
eden_dsmod_get_extensions(uint32_t version, uint64_t hash) {
    return version == Extensions.version && hash == Extensions.abi_hash ? &Extensions : nullptr;
}

extern "C" __attribute__((visibility("default"))) const EdenDsmodFontExtensions*
eden_dsmod_get_font_extensions(uint32_t version, uint64_t hash) {
    return version == Fonts.version && hash == Fonts.abi_hash ? &Fonts : nullptr;
}
