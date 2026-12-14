// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/mods/dsmod_module_abi.h"

#include "eevee_bag.h"
#include "eevee_battle_icon.h"
#include "eevee_commands.h"
#include "eevee_party_details.h"
#include "eevee_details_style.h"
#include "eevee_page_style.h"
#include "eevee_map_state.h"
#include "eevee_ground_probe.h"
#include "eevee_scene_animation.h"
#include "eevee_popup_menu.h"
#include "za_type_matchup.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <deque>
#include <limits>
#include <mutex>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace {
// Eevee's virtual Party::GetMember looks up the slot in the game's live PokÃƒÆ’Ã‚Â©mon
// storage. The base Party object contains allocated placeholder PokÃƒÆ’Ã‚Â©mon.
constexpr uint64_t GameStateGot = 0x15FAD08;
constexpr uint64_t PlayerDataOffset = 0x98;
constexpr uint64_t PlayerStorageOwnerOffset = 0x58;
constexpr uint64_t StorageOffset = 0xB0;
constexpr uint64_t StorageHeaderOffset = 0x3F7F8;
constexpr uint64_t PartyIndicesOffset = 0x54;
// The native Party object stores the selected field follower as a party-slot number.
constexpr uint64_t PlayerPartyOffset = 0x60;
constexpr uint64_t PartyFollowerOffset = 0x89;
constexpr uint8_t NoFollower = 6;
constexpr uint64_t StorageMembersOffset = 0x3F800;
constexpr uint64_t MemberAccessorOffset = 0x98;
constexpr unsigned StorageCapacity = 1000;
constexpr unsigned EmptySlot = 1001;
constexpr unsigned RecordSize = 260;
constexpr unsigned StoredSize = 232;
constexpr unsigned BlockSize = 56;
constexpr std::array<std::string_view, 1> Builds{"5831EC64D6B696FD"};
using Record = std::array<uint8_t, RecordSize>;
using Clock = std::chrono::steady_clock;
struct Toast {
    std::string message;
    Clock::time_point started{};
    float y{};
};

class ToastQueue {
public:
    void Push(std::string message) {
        pending.push_back({std::move(message)});
    }

    void Publish(const EdenDsmodHostApi& host, Clock::time_point now) {
        using namespace std::chrono_literals;
        constexpr unsigned visible = 6;
        constexpr int stride = 88;
        constexpr int fade_levels = 32;
        constexpr auto fade_in = 200ms;
        constexpr auto fade_out = 300ms;

        const auto lifetime = [](const Toast& toast) {
            return toast.message.size() > 55 ? 4900ms : 3900ms;
        };
        std::erase_if(pending, [&](const Toast& toast) {
            return toast.started != Clock::time_point{} && now - toast.started >= lifetime(toast);
        });
        using Seconds = std::chrono::duration<float>;
        const auto step = std::clamp(Seconds(now - last_sample).count() / 0.10f, 0.0f, 1.0f);
        last_sample = now;

        for (unsigned i = 0; i < visible && i < pending.size(); ++i) {
            auto& toast = pending[i];
            const float target = i * stride;
            if (toast.started == Clock::time_point{}) {
                toast.started = now;
                toast.y = i ? pending[i - 1].y + stride : target;
            } else {
                toast.y += (target - toast.y) * step;
            }

            const auto age = now - toast.started;
            const float alpha = std::min({1.0f, Seconds(age) / Seconds(fade_in),
                                          Seconds(lifetime(toast) - age) / Seconds(fade_out)});
            const auto level = static_cast<int>(alpha * fade_levels + 0.5f);
            if (!level)
                continue;

            char key[32], prefix[16];
            std::snprintf(key, sizeof(key), "toast_%u_alpha", i);
            host.publish_i64(host.userdata, key, level);
            std::snprintf(key, sizeof(key), "toast_%u_y", i);
            host.publish_i64(host.userdata, key, static_cast<int64_t>(toast.y + 0.5f));
            std::snprintf(prefix, sizeof(prefix), "{c:#%02X25282D}", static_cast<unsigned>((level * 255) / fade_levels));
            const auto text = std::string(prefix) + toast.message + "{/c}";
            std::snprintf(key, sizeof(key), "toast_%u_text", i);
            host.publish_text(host.userdata, key, text.c_str());
        }
    }

private:
    std::deque<Toast> pending;
    Clock::time_point last_sample{};
};

std::string UsedItemMessage(std::string_view name) {
    // HP and X start with vowel sounds when read aloud.
    const bool needs_an = name.starts_with("HP ") || name.starts_with("X ") ||
        (!name.empty() && std::string_view("AEIOUaeiou").find(name.front()) != std::string_view::npos);
    std::string message = needs_an ? "Used an " : "Used a ";
    message.append(name);
    message += '.';
    return message;
}

constexpr uint32_t MessageTokenMailbox = 468;
constexpr uint32_t MessageRequestMailbox = 472;
constexpr std::array<uint32_t, 2> MessageVisibleMailboxes{488, 496};
constexpr uint32_t FieldSceneTickMailbox = 504;
constexpr uint32_t BattleCommandOpenMailbox = 508;
constexpr auto MessageFreshness = std::chrono::milliseconds(100);

struct Member {
    uint64_t address{};
    std::array<char, 49> name{};
    std::array<char, 24> icon{};
    std::array<unsigned, 4> moves{}, move_pp{}, move_pp_ups{};
    std::array<unsigned, 6> awakening{};
    uint32_t record_seed{};
    uint32_t status{};
    unsigned combat_power{};
    std::array<unsigned, 5> stats{};
    uint32_t trainer_id{};
    unsigned species{}, form{}, gender{}, level{}, ball{}, nature{};
    unsigned hp{};
    unsigned max_hp{};
};

enum class Popup { Closed, Menu, Details };

struct DoubleBattleDraft {
    std::array<uint64_t, 4> battlers{};
    int move_slot{-1};
    uint32_t move{}, token{};
    unsigned actor{}, targets{};
    bool available{};
    Clock::time_point expires{};
};

constexpr int GroupTargetConfirmation = 1 << 4;
constexpr unsigned NativeGroupTarget = 1;

// Mirror the target view's move-range table. Zero means the move resolves
// without a picker. Special cases such as Curse stay on the native path.
int DoubleMoveTargets(std::span<const uint8_t> move, unsigned move_id, unsigned actor) {
    if (move.size() <= 0x14 || move_id == 174)
        return -1;
    constexpr std::array ranges{0, 1, 6, 3, 2, 4, 7, 9, 8, 10, 11, 12, 13, 14};
    const int own = 1 << (2 * actor);
    const int ally = 1 << (2 * (1 - actor));
    switch (ranges[move[0x14]]) {
    case 0: case 1: return 10 | ally;
    case 3: return 10;
    case 2: case 4: return GroupTargetConfirmation;
    case 5: return own | ally;
    case 6: return ally;
    case 9: case 10: case 14: return own;
    default: return 0;
    }
}

// IDs 1 through 6 are persisted by the manifest's field navigation.
constexpr std::array FieldTabs{"party", "box", "pokedex", "bag", "map", "trainer"};

struct State {
    bool field_tab_sampled{};
    bool field_tab_restore_pending{true};
    eevee::LiveMap map;
    eevee::GroundProbe ground_probe;
    eevee::SceneAnimation scene_animation;
    eevee::EnvironmentalBackground environment;
    eevee::LiveBag bag;
    Clock::time_point next_read{};
    std::array<Member, 6> party{};
    bool ready{};
    size_t battle_member{};
    EdenDsmodHostExtensions battle_mailbox{};
    uint32_t message_token{};
    Clock::time_point message_sampled{};
    uint32_t field_scene_tick{};
    Clock::time_point field_scene_sampled{};
    std::array<uint32_t, MessageVisibleMailboxes.size()> message_visible_ticks{};
    std::array<Clock::time_point, MessageVisibleMailboxes.size()> message_visible_sampled{};
    bool in_battle{};
    bool in_catch{};
    bool encounter_visible{};
    bool catch_ready{};
    bool was_item_details{}, return_from_item_details{};
    eevee::BagItem details_item{};
    uint32_t catch_selected_ball{};
    bool catch_aiming{};
    bool catch_aim_page{};
    bool catch_enter_pending{};
    bool catch_leave_pending{};
    bool catch_page_aimed{};
    uint32_t catch_tick{}, catch_item_tick{};
    unsigned catch_item_id{};
    Clock::time_point catch_last_tick{}, catch_item_expires{};
    bool battle_switch_ready{}, battle_forced_switch{}, battle_forced_return{};
    uint32_t battle_forced_tick{}, battle_forced_mask{};
    Clock::time_point battle_forced_sampled{}, battle_forced_expires{};
    uint32_t battle_switch_actor{}, battle_reserved_switch_slot{};
    std::array<uint64_t, 2> battle_active_members{};
    bool battle_double_format{};
    uint32_t battle_item_actor{};
    ToastQueue toasts;
    struct SwitchChoice {
        int slot{-1};
        uint64_t address{};
        uint32_t seed{};
        uint32_t actor{}, tick{};
        Clock::time_point expires{};
    } battle_switch;
    int field_return_page{5};
    std::array<uint64_t, 6> battle_party_status{};
    std::array<size_t, 6> battle_party_order{0, 1, 2, 3, 4, 5};
    std::array<std::array<uint32_t, 4>, 6> battle_party_moves{};
    eevee::CommandChannel commands;
    bool battle_mailbox_logged{};
    uint32_t battle_target_tick{}, battle_targets{};
    std::array<char, 40> battle_active_icon{};
    Clock::time_point battle_target_sampled{};
    Clock::time_point battle_move_target_deadline{};
    bool battle_move_target_seen{};
    std::array<uint64_t, 4> battle_last_moves{};
    uint32_t battle_move_snapshot{};
    Clock::time_point battle_move_last_snapshot{};
    uint32_t battle_skill_tick{};
    Clock::time_point battle_skill_last_tick{};
    bool battle_skill_open{};
    uint32_t battle_skill_usable{};
    uint32_t battle_command_tick{};
    Clock::time_point battle_command_last_tick{}, battle_item_expires{};
    std::array<uint32_t, 4> battle_displayed_moves{};
    struct MoveChoice {
        int slot{-1};
        uint32_t move{};
        uint32_t direct_tick{};
        Clock::time_point expires{};
    } battle_choice;
    DoubleBattleDraft double_draft;
    std::array<int, 2> opponent_types{-1, -1};
    bool logged{};
    Popup popup{Popup::Closed};
    uint64_t selected{};
    int64_t details_tab{};
    int party_swap_source{-1}, party_swap_target{-1};
    uint8_t follower{NoFollower};
    bool follower_known{};
    int follower_request{-1};
    uint8_t follower_expected{NoFollower};
    uint64_t follower_member{};
    uint32_t follower_seed{};
    uint64_t party_swap_target_address{};
    uint32_t party_swap_seed{}, party_swap_target_seed{};
    uint32_t party_menu_tick{};
    Clock::time_point party_menu_last_tick{};
    Clock::time_point party_swap_observe_until{};
    uint32_t bag_field_tick{}, evolution_item_tick{};
    bool escape_rope_allowed{};
    Clock::time_point evolution_item_last_tick{};
    bool evolution_item_active{};
    Member candy_before{};
    Member candy_after{};
    unsigned candy_result_item{};
    unsigned evolution_move{};
    uint32_t evolution_trace{}, fade_trace_next{};
    Clock::time_point bag_field_last_tick{};
    unsigned bag_consumer{};
    uint32_t summary_tick{};
    Clock::time_point summary_last_tick{};
    int64_t detail_move{-1};
    struct MoveSwap {
        int64_t source{-1}, destination{-1};
        uint32_t seed{};
        std::array<unsigned, 4> moves{};
        Clock::time_point observe_until{};
    } swap;
    EdenDsmodHostWriteApi writer{};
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

uint32_t RecordSeed(const Record& record) {
    return Read16(record.data()) | (uint32_t(Read16(record.data() + 2)) << 16);
}

std::string_view BlockOrder(uint32_t seed) {
    // Each row maps a logical block to its position in the encrypted record.
    constexpr std::array<std::string_view, 24> blocks{
        "0123", "0132", "0213", "0312", "0231", "0321", "1023", "1032",
        "2013", "3012", "2031", "3021", "1203", "1302", "2103", "3102",
        "2301", "3201", "1230", "1320", "2130", "3120", "2310", "3210",
    };
    return blocks[((seed >> 13) & 31) % blocks.size()];
}

Record DecodeRecord(Record raw, bool encrypted) {
    const auto seed = RecordSeed(raw);
    if (encrypted) {
        XorWords(std::span{raw}.subspan(8, StoredSize - 8), seed);
        XorWords(std::span{raw}.subspan(StoredSize), seed);
    }
    Record result = raw;
    const auto order = BlockOrder(seed);
    for (unsigned block = 0; block < order.size(); ++block) {
        std::copy_n(raw.begin() + 8 + BlockSize * (order[block] - '0'), BlockSize,
                    result.begin() + 8 + BlockSize * block);
    }
    return result;
}

uint16_t RecordChecksum(const Record& record) {
    uint16_t checksum = 0;
    for (unsigned i = 8; i < StoredSize; i += 2)
        checksum += Read16(record.data() + i);
    return checksum;
}

Record EncodeCore(Record record, bool encrypted) {
    const auto checksum = RecordChecksum(record);
    record[6] = uint8_t(checksum);
    record[7] = uint8_t(checksum >> 8);
    const auto seed = RecordSeed(record);
    const auto order = BlockOrder(seed);
    Record raw = record;
    for (unsigned block = 0; block < order.size(); ++block) {
        std::copy_n(record.begin() + 8 + BlockSize * block, BlockSize,
                    raw.begin() + 8 + BlockSize * (order[block] - '0'));
    }
    if (encrypted)
        XorWords(std::span{raw}.subspan(8, StoredSize - 8), seed);
    return raw;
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

uint64_t ResolvePlayer(const EdenDsmodHostApi& host) {
    const auto got = ReadPointer(host, host.main_base + GameStateGot);
    const auto game = ReadPointer(host, got);
    return game ? ReadPointer(host, game + PlayerDataOffset) : 0;
}

uint64_t ResolveStorage(const EdenDsmodHostApi& host) {
    const auto player = ResolvePlayer(host);
    const auto owner = player ? ReadPointer(host, player + PlayerStorageOwnerOffset) : 0;
    return owner ? ReadPointer(host, owner + StorageOffset) : 0;
}

// Six party slots, the partner's storage index, then the number of stored PokÃƒÆ’Ã‚Â©mon.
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
        const unsigned species = Read16(record.data() + 8);
        if (RecordChecksum(record) != Read16(record.data() + 6) || species == 0)
            return false;
        has_member = true;
        const unsigned level = record[0xEC];
        const unsigned hp = Read16(record.data() + 0xF0);
        const unsigned max_hp = Read16(record.data() + 0xF2);
        if (level < 1 || level > 100 || max_hp == 0 || hp > max_hp)
            return false;

        member.address = pokemon;
        member.record_seed = RecordSeed(record);
        member.status = eevee::ReadLittleEndian<uint32_t>(record, 0xE8);
        member.hp = hp;
        member.max_hp = max_hp;
        member.species = species;
        member.form = record[0x1D] >> 3;
        member.gender = (record[0x1D] >> 1) & 3;
        member.level = level;
        member.nature = record[0x1C];
        // The game's stat order puts Speed after Special Attack and Special Defense.
        constexpr std::array<size_t, 6> awakening_offsets{0x24, 0x25, 0x26, 0x28, 0x29, 0x27};
        for (size_t i = 0; i < awakening_offsets.size(); ++i)
            member.awakening[i] = record[awakening_offsets[i]];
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

bool SwapLiveMoves(const State& state, const EdenDsmodHostApi& host, const Member& member) {
    const auto& swap = state.swap;
    if (!state.writer.write_batch || swap.source < 0 || swap.destination < 0 ||
        swap.source >= 4 || swap.destination >= 4 || swap.source == swap.destination ||
        member.record_seed != swap.seed || member.moves != swap.moves ||
        !member.moves[swap.source] || !member.moves[swap.destination])
        return false;

    // Compare the live pointer chain and complete core inside the suspended guest
    // batch. No write is applied if the PokÃƒÆ’Ã‚Â©mon moved, changed, or was replaced.
    std::array<EdenDsmodWriteOp, 16> ops{};
    size_t count = 0;
    const auto add_op = [&](uint64_t address, uint32_t size, const void* expected, const void* value) {
        ops[count++] = {address, size, 0, expected, value};
    };
    std::array<uint64_t, 9> pointers{};
    size_t pointer_count = 0;
    const auto guard_pointer = [&](uint64_t address) -> uint64_t {
        const auto pointer = ReadPointer(host, address);
        if (pointer) {
            pointers[pointer_count] = pointer;
            add_op(address, sizeof(pointer), &pointers[pointer_count], &pointers[pointer_count]);
            ++pointer_count;
        }
        return pointer;
    };
    const auto got = guard_pointer(host.main_base + GameStateGot);
    const auto game = got ? guard_pointer(got) : 0;
    const auto player = game ? guard_pointer(game + PlayerDataOffset) : 0;
    const auto owner = player ? guard_pointer(player + PlayerStorageOwnerOffset) : 0;
    const auto storage = owner ? guard_pointer(owner + StorageOffset) : 0;
    const auto header = storage ? guard_pointer(storage + StorageHeaderOffset) : 0;
    PartyIndices indices{};
    if (!header || !host.read_memory(host.userdata, header + PartyIndicesOffset,
                                      indices.data(), sizeof(indices)) ||
        indices.back() > StorageCapacity)
        return false;
    add_op(header + PartyIndicesOffset, sizeof(indices), &indices, &indices);
    bool found = false;
    for (unsigned slot = 0; slot < state.party.size(); ++slot) {
        if (state.party[slot].address != member.address || indices[slot] >= indices.back())
            continue;
        const auto address = storage + StorageMembersOffset + indices[slot] * sizeof(uint64_t);
        found = guard_pointer(address) == member.address;
        break;
    }
    if (!found)
        return false;

    const auto accessor = guard_pointer(member.address + MemberAccessorOffset);
    AccessorData data{};
    constexpr auto accessor_bytes = offsetof(AccessorData, encrypted) + 1;
    Record expected{};
    if (!accessor || !host.read_memory(host.userdata, accessor + 8, &data, accessor_bytes) ||
        !data.core || !data.calc || data.encrypted > 1 ||
        !host.read_memory(host.userdata, data.core, expected.data(), StoredSize))
        return false;
    add_op(accessor + 8, accessor_bytes, &data, &data);
    auto decoded = DecodeRecord(expected, data.encrypted != 0);
    if (RecordSeed(decoded) != swap.seed || RecordChecksum(decoded) != Read16(decoded.data() + 6))
        return false;
    for (size_t i = 0; i < swap.moves.size(); ++i) {
        if (Read16(decoded.data() + 0x5A + 2 * i) != swap.moves[i])
            return false;
    }
    const auto source = static_cast<size_t>(swap.source);
    const auto destination = static_cast<size_t>(swap.destination);
    for (size_t byte = 0; byte < 2; ++byte)
        std::swap(decoded[0x5A + 2 * source + byte], decoded[0x5A + 2 * destination + byte]);
    std::swap(decoded[0x62 + source], decoded[0x62 + destination]);
    std::swap(decoded[0x66 + source], decoded[0x66 + destination]);
    const auto encoded = EncodeCore(decoded, data.encrypted != 0);
    for (unsigned offset = 0; offset < StoredSize; offset += 64)
        add_op(data.core + offset, std::min(64u, StoredSize - offset),
               expected.data() + offset, encoded.data() + offset);
    return state.writer.write_batch(state.writer.userdata, ops.data(), count);
}

bool SwapLiveParty(const State& state, const EdenDsmodHostApi& host) {
    const auto source = state.party_swap_source, target = state.party_swap_target;
    if (!state.writer.write_batch || source < 0 || target < 0 ||
        unsigned(source) >= state.party.size() || unsigned(target) >= state.party.size() ||
        source == target || !state.ready || state.party[source].address != state.selected ||
        state.party[source].record_seed != state.party_swap_seed ||
        state.party[target].address != state.party_swap_target_address ||
        state.party[target].record_seed != state.party_swap_target_seed)
        return false;

    std::array<uint64_t, 9> expected{};
    std::array<EdenDsmodWriteOp, 11> ops{};
    uint32_t count = 0;
    const auto follow = [&](uint64_t address) {
        if (!address)
            return uint64_t{0};
        auto& pointer = expected[count];
        pointer = ReadPointer(host, address);
        if (pointer)
            ops[count++] = {address, sizeof(pointer), 0, &pointer, &pointer};
        return pointer;
    };
    const auto got = follow(host.main_base + GameStateGot);
    const auto game = follow(got);
    const auto player = follow(game ? game + PlayerDataOffset : 0);
    const auto owner = follow(player ? player + PlayerStorageOwnerOffset : 0);
    const auto storage = follow(owner ? owner + StorageOffset : 0);
    const auto header = follow(storage ? storage + StorageHeaderOffset : 0);
    PartyIndices indices{};
    if (!header || !host.read_memory(host.userdata, header + PartyIndicesOffset,
                                     indices.data(), sizeof(indices)) ||
        indices.back() > StorageCapacity || indices[source] >= indices.back() ||
        indices[target] >= indices.back() || indices[source] == indices[target])
        return false;
    if (follow(storage + StorageMembersOffset + indices[source] * sizeof(uint64_t)) != state.selected ||
        follow(storage + StorageMembersOffset + indices[target] * sizeof(uint64_t)) !=
            state.party_swap_target_address)
        return false;

    const auto party = follow(player + PlayerPartyOffset);
    uint8_t follower{};
    if (!party || !host.read_memory(host.userdata, party + PartyFollowerOffset,
                                    &follower, sizeof(follower)) || follower > NoFollower)
        return false;
    const uint8_t reordered_follower = follower == source ? static_cast<uint8_t>(target)
        : follower == target ? static_cast<uint8_t>(source) : follower;
    ops[count++] = {party + PartyFollowerOffset, sizeof(follower), 0,
                    &follower, &reordered_follower};

    auto reordered = indices;
    std::swap(reordered[source], reordered[target]);
    ops[count++] = {header + PartyIndicesOffset, sizeof(indices), 0, &indices, &reordered};
    return state.writer.write_batch(state.writer.userdata, ops.data(), count);
}

bool ChangeLiveFollower(const State& state, const EdenDsmodHostApi& host) {
    const auto slot = state.follower_request;
    if (!state.writer.write_batch || state.in_battle || !state.ready || slot < 0 ||
        static_cast<size_t>(slot) >= state.party.size() ||
        state.party[slot].address != state.follower_member ||
        state.party[slot].record_seed != state.follower_seed)
        return false;

    std::array<uint64_t, 8> expected{};
    std::array<EdenDsmodWriteOp, 10> ops{};
    uint32_t count = 0;
    const auto follow = [&](uint64_t address) {
        if (!address)
            return uint64_t{0};
        auto& pointer = expected[count];
        pointer = ReadPointer(host, address);
        if (pointer)
            ops[count++] = {address, sizeof(pointer), 0, &pointer, &pointer};
        return pointer;
    };
    const auto got = follow(host.main_base + GameStateGot);
    const auto game = follow(got);
    const auto player = follow(game ? game + PlayerDataOffset : 0);
    const auto party = follow(player ? player + PlayerPartyOffset : 0);
    const auto owner = follow(player ? player + PlayerStorageOwnerOffset : 0);
    const auto storage = follow(owner ? owner + StorageOffset : 0);
    const auto header = follow(storage ? storage + StorageHeaderOffset : 0);
    PartyIndices indices{};
    if (!party || !header || !host.read_memory(host.userdata, header + PartyIndicesOffset,
                                               indices.data(), sizeof(indices)) ||
        indices.back() > StorageCapacity || indices[slot] >= indices.back() ||
        indices[slot] == indices[6] ||
        follow(storage + StorageMembersOffset + indices[slot] * sizeof(uint64_t)) != state.follower_member)
        return false;
    ops[count++] = {header + PartyIndicesOffset, sizeof(indices), 0, &indices, &indices};
    const auto target = state.follower_expected == slot ? NoFollower : static_cast<uint8_t>(slot);
    ops[count++] = {party + PartyFollowerOffset, sizeof(target), 0, &state.follower_expected, &target};
    return state.writer.write_batch(state.writer.userdata, ops.data(), count);
}

void PublishMoveDetails(const EdenDsmodHostApi& host, const eevee::DetailsText& names,
                        unsigned move, std::span<const uint8_t> entry,
                        const char* prefix, const char* suffix);

size_t BattlePartySlot(const State& state, const Member& member) {
    const uint64_t identity = member.record_seed | (uint64_t{member.species} << 32);
    const auto found = std::ranges::find_if(state.battle_party_status, [&](uint64_t row) {
        return (row & 0xffffffffffffULL) == identity;
    });
    return static_cast<size_t>(found - state.battle_party_status.begin());
}

uint64_t BattlePartyRecord(const State& state, const Member& member) {
    const auto slot = BattlePartySlot(state, member);
    return slot < state.battle_party_status.size() ? state.battle_party_status[slot] : 0;
}

unsigned BagMovePp(const State& state, const Member& pokemon, size_t slot) {
    if (!state.in_battle)
        return pokemon.move_pp[slot];
    const auto roster_slot = BattlePartySlot(state, pokemon);
    if (roster_slot >= state.battle_party_moves.size())
        return std::numeric_limits<unsigned>::max();
    const auto row = state.battle_party_moves[roster_slot][slot];
    return (row & 0xffff) == pokemon.moves[slot] ? row >> 16 : std::numeric_limits<unsigned>::max();
}

bool BagCanRestorePp(const State& state, const Member& pokemon, size_t slot) {
    const auto move = eevee::MoveData(state.detail_text.move_data, pokemon.moves[slot]);
    return pokemon.moves[slot] && !move.empty() &&
           BagMovePp(state, pokemon, slot) < move[5] * (5 + std::min(pokemon.move_pp_ups[slot], 3u)) / 5;
}

unsigned BagTmMove(const eevee::LiveBag& bag, unsigned item) {
    const unsigned index = item - 328;
    return bag.selected == eevee::TmBagPocket && index < bag.tm_moves.size() ? bag.tm_moves[index] : 0;
}

unsigned BagTmMove(const eevee::LiveBag& bag) {
    return BagTmMove(bag, bag.source.id);
}

bool BagMoveAvailable(const State& state, const Member& pokemon, size_t slot, unsigned item) {
    if (!state.in_battle && BagTmMove(state.bag, item))
        return std::ranges::find(pokemon.moves, 0u) == pokemon.moves.end();
    if (eevee::MoveItemFor(item) == eevee::MoveItem::Restore)
        return BagCanRestorePp(state, pokemon, slot);
    const auto move = eevee::MoveData(state.detail_text.move_data, pokemon.moves[slot]);
    if (move.empty())
        return false;
    switch (eevee::MoveItemFor(item)) {
    case eevee::MoveItem::Boost:
        return move[5] > 4 && pokemon.move_pp_ups[slot] < 3;
    case eevee::MoveItem::Restore:
    case eevee::MoveItem::None:
        return false;
    }
    return false;
}

bool BagMoveAvailable(const State& state, const Member& pokemon, size_t slot) {
    return BagMoveAvailable(state, pokemon, slot, state.bag.source.id);
}

uint64_t MemberIdentity(const Member& member) {
    return member.record_seed | (uint64_t{member.species} << 32);
}

size_t BattleActivePartySlot(const State& state, size_t active_slot) {
    const auto identity = state.battle_active_members[active_slot];
    if (!identity)
        return state.party.size();
    const auto member = std::ranges::find_if(state.party, [identity](const auto& candidate) {
        return MemberIdentity(candidate) == identity;
    });
    return static_cast<size_t>(member - state.party.begin());
}

void UpdateBattlePartyOrder(State& state) {
    state.battle_party_order = {0, 1, 2, 3, 4, 5};
    if (!state.in_battle)
        return;
    const auto rank = [&](size_t slot) {
        const auto& member = state.party[slot];
        const auto identity = MemberIdentity(member);
        const auto active = std::ranges::find(state.battle_active_members, identity);
        if (identity && active != state.battle_active_members.end())
            return static_cast<size_t>(active - state.battle_active_members.begin());
        return state.battle_active_members.size() + BattlePartySlot(state, member);
    };
    std::stable_sort(state.battle_party_order.begin(), state.battle_party_order.end(),
                     [&](size_t left, size_t right) { return rank(left) < rank(right); });
}

eevee::BattleItemTarget BattleItemTargetFor(const State& state, unsigned id) {
    return eevee::BattleItemTargetFor(state.bag.battle_selected, id, state.battle_double_format);
}

unsigned BagCandyCost(const eevee::LiveBag& bag, const eevee::BagItem& item, const Member& member) {
    if (item.id == eevee::RareCandyId)
        return member.level > 0 && member.level < 100 ? 1 : 0;
    return eevee::CandyCost(bag.candy_table, item.id, member.species, member.level, member.awakening);
}

bool BagTargetAvailable(const State& state, size_t slot, const eevee::BagItem& item) {
    if (!state.ready || !item.id)
        return false;
    const auto& pokemon = state.party[slot];
    if (!pokemon.address)
        return false;
    const auto& bag = state.bag;
    unsigned hp = pokemon.hp, status = pokemon.status;
    if (state.in_battle) {
        const auto record = BattlePartyRecord(state, pokemon);
        if (!record)
            return false;
        hp = static_cast<unsigned>(record >> 52);
        const auto target = BattleItemTargetFor(state, item.id);
        if (target == eevee::BattleItemTarget::Active)
            return hp && std::ranges::find(state.battle_active_members, MemberIdentity(pokemon)) !=
                         state.battle_active_members.end();
        if (target != eevee::BattleItemTarget::Party)
            return false;
        status = static_cast<unsigned>((record >> 48) & 0xf);
    } else if (const auto move = BagTmMove(bag, item.id)) {
        return std::ranges::find(pokemon.moves, move) == pokemon.moves.end() &&
               eevee::CanLearnTm(state.detail_text.personal, pokemon.species, pokemon.form, item.id - 328);
    }
    if (!state.in_battle && item.id == eevee::RareCandyId)
        return BagCandyCost(bag, item, pokemon) != 0;
    if (!state.in_battle && eevee::IsEvolutionStone(item.id))
        return eevee::CanUseEvolutionStone(item.id, pokemon.species, pokemon.form);
    const auto move_item = eevee::MoveItemFor(item.id);
    if (move_item != eevee::MoveItem::None) {
        if (state.in_battle && !hp)
            return false;
        for (size_t i = 0; i < pokemon.moves.size(); ++i)
            if (BagMoveAvailable(state, pokemon, i, item.id))
                return true;
        return false;
    }
    if (!state.in_battle && bag.selected == eevee::CandyBagPocket) {
        const auto cost = BagCandyCost(bag, item, pokemon);
        return cost && cost <= item.count;
    }
    const auto& effect = bag.party_items[item.id];
    if (effect.CanUse(hp, pokemon.max_hp, status))
        return true;
    if (effect.restore_all_pp && (!state.in_battle || hp)) {
        for (size_t i = 0; i < pokemon.moves.size(); ++i)
            if (BagCanRestorePp(state, pokemon, i))
                return true;
    }
    return false;
}

bool BagTargetAvailable(const State& state, size_t slot) {
    return BagTargetAvailable(state, slot, state.bag.source);
}

bool BagUseAvailable(const State& state, const eevee::BagItem& item) {
    if (!item.id)
        return false;
    if (state.in_battle && BattleItemTargetFor(state, item.id) == eevee::BattleItemTarget::None)
        return state.battle_switch_actor > 0 && state.battle_switch_actor <= 2 &&
               (state.battle_party_status[state.battle_switch_actor - 1] >> 52);
    if (!state.in_battle) {
        const auto field_use = eevee::FieldUseFor(item.id);
        if (field_use != eevee::BagFieldUse::None)
            return state.bag.selected == eevee::GeneralBagPocket &&
                   (field_use != eevee::BagFieldUse::EscapeRope || state.escape_rope_allowed);
    }
    for (size_t i = 0; i < state.party.size(); ++i)
        if (BagTargetAvailable(state, i, item))
            return true;
    return false;
}

bool BagUseAvailable(const State& state) {
    return BagUseAvailable(state, state.bag.source);
}

bool CatchBagActionAvailable(const State& state, const eevee::BagItem& item) {
    return state.catch_ready && !state.commands.Pending() &&
           (eevee::IsCatchBerry(item.id) ||
            (eevee::IsCatchBall(item.id) && item.id != state.catch_selected_ball));
}

bool BagCanSwap(const State& state) {
    const auto& bag = state.bag;
    return !state.in_battle && !state.in_catch && state.writer.write_batch &&
           bag.pockets[bag.selected].size() > 1;
}

std::string_view BagParentPage(std::string_view page) {
    if (page == "bag_details" || page == "battle_item_details" || page == "wild_catch_bag_details")
        page.remove_suffix(std::string_view("_details").size());
    return page;
}

void PublishBagMoveCard(const EdenDsmodHostApi&, const eevee::DetailsText&, unsigned, unsigned, unsigned, bool, const char*, const char*, bool);

void PublishItemDetails(State& state, const EdenDsmodHostApi& host, eevee::BagView view) {
    auto& bag = state.bag;
    const auto* item = !bag.ready ? nullptr : view == eevee::BagView::Catch ?
        eevee::CatchBagRow(bag, bag.source_row) : view == eevee::BagView::Battle ?
        eevee::BattleBagRow(bag, bag.source_row) : bag.Find(bag.source.id);
    const bool present = item && item->id == bag.source.id && item->offset == bag.source.offset;
    const bool available = present && (bag.action == eevee::BagAction::Menu || bag.action == eevee::BagAction::Closed);
    const bool use = available && (view == eevee::BagView::Catch ?
        CatchBagActionAvailable(state, *item) : BagUseAvailable(state, *item));
    host.publish_i64(host.userdata, "bag_detail_use", use);
    host.publish_text(host.userdata, "bag_detail_use_text",
                      use && view == eevee::BagView::Catch && eevee::IsCatchBall(item->id) ? "Switch" :
                      present && view == eevee::BagView::Field && BagTmMove(bag, item->id) ? "Teach" : "Use");
    host.publish_i64(host.userdata, "bag_detail_present", present);
    if (!present)
        return;
    bag.source = *item;
    const auto tm_move = view == eevee::BagView::Field ? BagTmMove(bag, item->id) : 0;
    host.publish_i64(host.userdata, "bag_detail_tm", tm_move != 0);
    host.publish_i64(host.userdata, "bag_detail_item", tm_move == 0);
    if (tm_move) {
        const auto entry = eevee::MoveData(state.detail_text.move_data, tm_move);
        PublishBagMoveCard(host, state.detail_text, tm_move, entry.empty() ? 0 : entry[5], 0, true, "bag_detail_move", "", false);
    }
    if (bag.descriptions.empty()) {
        const auto data = eevee::ReadDetailsFile(host, "romfs:/bin/message/English/common/iteminfo.dat", 256 * 1024);
        if (!data.empty() && sw_text::ReadDat(data.data(), data.size(), bag.descriptions)) {
            for (auto& description : bag.descriptions)
                for (size_t pos = 0; (pos = description.find("\\n", pos)) != std::string::npos; ++pos)
                    description.replace(pos, 2, " ");
        }
    }
    char value[64], fallback[24];
    std::snprintf(value, sizeof(value), "%sitem_%04u^j", eevee::BallKeyPrefix.data(), eevee::BagIcon(item->id, bag, state.detail_text.move_data));
    host.publish_text(host.userdata, "bag_detail_icon", value);
    std::snprintf(fallback, sizeof(fallback), "Item %u", item->id);
    host.publish_text(host.userdata, "bag_detail_name", eevee::NameAt(bag.names, item->id, fallback));
    if (bag.hide_quantity[item->id])
        value[0] = 0;
    else
        std::snprintf(value, sizeof(value), "\xC3\x97%u", item->count);
    host.publish_text(host.userdata, "bag_detail_quantity", value);
    host.publish_text(host.userdata, "bag_detail_description", eevee::NameAt(bag.descriptions, item->id, ""));
}

bool SwapBagItems(State& state, const EdenDsmodHostApi& host) {
    auto& bag = state.bag;
    if (!bag.ready || !bag.source.id || !bag.destination.id || !state.writer.write_batch ||
        state.in_battle || bag.source.offset == bag.destination.offset)
        return false;

    std::array<uint64_t, 10> pointers{};
    std::array<EdenDsmodWriteOp, 15> ops{};
    uint32_t count = 0;
    const auto follow = [&](uint64_t address) -> uint64_t {
        auto& pointer = pointers[count];
        pointer = ReadPointer(host, address);
        if (pointer)
            ops[count++] = {address, sizeof(pointer), 0, &pointer, &pointer};
        return pointer;
    };
    const auto got = follow(host.main_base + GameStateGot);
    const auto game = follow(got);
    const auto player = follow(game ? game + PlayerDataOffset : 0);
    const auto owner = follow(player ? player + PlayerStorageOwnerOffset : 0);
    const auto item = follow(owner ? owner + eevee::BagOwnerOffset : 0);
    if (!item || item + eevee::BagInventoryOffset != bag.inventory ||
        follow(item + eevee::BagFirstPocketOffset) != bag.inventory)
        return false;
    const auto row = [&](const eevee::BagItem& entry) { return bag.inventory + entry.offset; };
    ops[count++] = {row(bag.source), sizeof(uint32_t), 0, &bag.source.packed, &bag.destination.packed};
    ops[count++] = {row(bag.destination), sizeof(uint32_t), 0, &bag.destination.packed, &bag.source.packed};
    return state.writer.write_batch(state.writer.userdata, ops.data(), count);
}

bool SendCandyTable(const State& state) {
    const auto& mailbox = state.battle_mailbox;
    const auto& table = state.bag.candy_table;
    if (table.size() != eevee::CandyTableSize)
        return false;
    for (size_t offset = 0; offset < table.size(); offset += sizeof(uint32_t)) {
        if (!mailbox.store_u32(mailbox.userdata, eevee::CandyTableMailbox + offset,
                               eevee::ReadLittleEndian<uint32_t>(table, offset)))
            return false;
    }
    return true;
}

void FinishBagAction(State& state, const EdenDsmodHostApi& host, bool applied, unsigned spent = 1,
                     bool report_failure = true) {
    auto& bag = state.bag;
    const bool use = bag.action == eevee::BagAction::Use;
    const auto previous = bag.source;
    const auto player = ResolvePlayer(host);
    const auto owner = player ? ReadPointer(host, player + PlayerStorageOwnerOffset) : 0;
    eevee::SampleLiveBag(bag, host, owner);
    if (applied && use) {
        state.ready = ReadParty(state, host);
        const auto* remaining = bag.ready ? bag.Find(previous.id) : nullptr;
        if (spent && remaining && remaining->offset == previous.offset &&
            remaining->count + spent == previous.count) {
            bag.source = *remaining;
            if (BagUseAvailable(state)) {
                bag.ClearTarget();
                return;
            }
        }
    }
    bag.Close();
    if (!applied && report_failure)
        state.toasts.Push("The item or target changed. Try again.");
}

bool CanBattleSwitch(const State& state, const Member& member) {
    if (!member.address)
        return false;
    if (state.battle_forced_switch) {
        const auto slot = BattlePartySlot(state, member);
        return slot < state.party.size() && (state.battle_forced_mask & (1u << slot));
    }
    if (!state.battle_switch_ready)
        return false;
    const uint64_t identity = member.record_seed | (uint64_t{member.species} << 32);
    if (std::ranges::find(state.battle_active_members, identity) != state.battle_active_members.end())
        return false;
    const auto slot = BattlePartySlot(state, member);
    if (state.battle_switch_actor == 2 && slot + 1 == state.battle_reserved_switch_slot)
        return false;
    const auto live = BattlePartyRecord(state, member);
    return live ? (live >> 52) != 0 : member.hp != 0;
}

bool HandleBagAction(State& state, std::string_view name, int64_t slot) {
    auto& bag = state.bag;
    if (name == "bag_candy_result_close") {
        state.candy_after = {};
        return true;
    }
    if (state.evolution_item_active) {
        const auto& mailbox = state.battle_mailbox;
        if (!state.evolution_move || !mailbox.store_u32)
            return false;
        if (name == "bag_move_back" || name == "bag_close") {
            if (!mailbox.store_u32(mailbox.userdata, eevee::EvolutionItemChoiceMailbox, eevee::SkipLevelMove))
                return false;
            state.evolution_move = 0;
            return true;
        }
        if (name != "bag_move" || slot < 0 || slot >= 4 || bag.target < 0)
            return false;
        const auto& pokemon = state.party[bag.target];
        if (pokemon.address != bag.target_address || pokemon.record_seed != bag.target_seed || !pokemon.moves[slot])
            return false;
        if (!mailbox.store_u32(mailbox.userdata, eevee::EvolutionItemChoiceMailbox,
                               (pokemon.moves[slot] << 8) | static_cast<unsigned>(slot)))
            return false;
        state.evolution_move = 0;
        return true;
    }
    if (name == "bag_close") {
        bag.Close();
        return true;
    }
    if (name == "bag_select") {
        if (slot < 0 || slot >= static_cast<int64_t>(eevee::BagPockets.size()))
            return false;
        bag.Close();
        bag.selected = static_cast<size_t>(slot);
        return true;
    }
    if (name == "bag_move_back" && bag.target >= 0 && bag.move_slot < 0) {
        bag.ClearTarget();
        return true;
    }
    if (name == "bag_move" && bag.ready && bag.target >= 0 &&
        bag.move_slot < 0 && slot >= 0 && slot < 4 && BagTargetAvailable(state, bag.target)) {
        const auto& pokemon = state.party[bag.target];
        if (pokemon.address != bag.target_address || pokemon.record_seed != bag.target_seed ||
            !BagMoveAvailable(state, pokemon, slot))
            return false;
        bag.move_slot = static_cast<int>(slot);
        bag.expected_move = pokemon.moves[slot];
        return true;
    }
    if (!bag.ready || bag.destination.id || bag.target >= 0 || bag.action == eevee::BagAction::UseImmediate ||
        state.commands.Pending(eevee::CommandKind::UseItem))
        return false;
    if (name == "bag_item") {
        if (slot < 0)
            return false;
        const auto& items = bag.pockets[bag.selected];
        const auto* displayed = state.in_battle ? eevee::BattleBagRow(bag, slot) :
            static_cast<size_t>(slot) < items.size() ? &items[slot] : nullptr;
        if (!displayed)
            return false;
        const auto item = *displayed;
        if (bag.action == eevee::BagAction::Swap) {
            if (bag.source.id == item.id)
                bag.Close();
            else
                bag.destination = item;
        } else if (bag.action == eevee::BagAction::Closed) {
            bag.source = item;
            bag.source_row = static_cast<size_t>(slot);
            bag.action = eevee::BagAction::Menu;
        }
        return true;
    }
    if (name == "bag_active_target") {
        if (!state.in_battle || slot < 0 || slot >= 2 ||
            BattleItemTargetFor(state, bag.source.id) != eevee::BattleItemTarget::Active)
            return false;
        return HandleBagAction(state, "bag_party_slot", BattleActivePartySlot(state, static_cast<size_t>(slot)));
    }
    if (name == "bag_target" && slot >= 0 && static_cast<size_t>(slot) < state.party.size())
        return HandleBagAction(state, "bag_party_slot", state.battle_party_order[slot]);
    if (name == "bag_party_slot" && bag.action == eevee::BagAction::Use && bag.target < 0 && slot >= 0 &&
        static_cast<size_t>(slot) < state.party.size() && BagTargetAvailable(state, slot)) {
        bag.target = static_cast<int>(slot);
        bag.target_address = state.party[slot].address;
        const auto& pokemon = state.party[slot];
        bag.target_seed = pokemon.record_seed;
        if (state.in_battle) {
            if (eevee::MoveItemFor(bag.source.id) != eevee::MoveItem::Restore)
                bag.move_slot = eevee::BattleItemNoMove;
        } else if (BagTmMove(bag)) {
            const auto empty = std::ranges::find(pokemon.moves, 0u);
            if (empty != pokemon.moves.end())
                bag.move_slot = static_cast<int>(empty - pokemon.moves.begin());
        } else if (eevee::MoveItemFor(bag.source.id) == eevee::MoveItem::None) {
            bag.move_slot = 0;
        }
        return true;
    }
    if (bag.action != eevee::BagAction::Menu)
        return false;
    if (name == "bag_swap" && !state.in_battle && state.writer.write_batch && bag.pockets[bag.selected].size() > 1) {
        bag.action = eevee::BagAction::Swap;
        state.toasts.Push("Tap another item to swap them, or tap the same item to cancel.");
        return true;
    }
    if (name == "bag_use" && BagUseAvailable(state)) {
        const bool immediate = state.in_battle ?
            BattleItemTargetFor(state, bag.source.id) == eevee::BattleItemTarget::None :
            eevee::FieldUseFor(bag.source.id) != eevee::BagFieldUse::None;
        if (state.in_battle)
            state.battle_item_actor = state.battle_switch_actor;
        bag.action = immediate ? eevee::BagAction::UseImmediate : eevee::BagAction::Use;
        return true;
    }
    return false;
}

void PublishBagMoveCard(const EdenDsmodHostApi& host, const eevee::DetailsText& names,
                        unsigned id, unsigned pp, unsigned pp_ups, bool enabled,
                        const char* prefix, const char* suffix, bool incoming = false) {
    char key[56], value[64];
    const auto field = [&](const char* name) {
        std::snprintf(key, sizeof(key), "%s_%s%s", prefix, name, suffix);
        return key;
    };
    const auto entry = eevee::MoveData(names.move_data, id);
    const unsigned type = entry.empty() || entry[0] >= 18 ? 18 : entry[0];
    host.publish_i64(host.userdata, field("present"), id != 0);
    host.publish_i64(host.userdata, field("usable"), enabled);
    PublishMoveDetails(host, names, id, entry, prefix, suffix);
    for (unsigned icon = 0; icon < 18; ++icon) {
        char binding[24];
        std::snprintf(binding, sizeof(binding), "type_icon_%u", icon);
        host.publish_i64(host.userdata, field(binding), id && icon == type);
    }
    if (!id)
        return;
    std::snprintf(value, sizeof(value), "%s%s%u,%u", eevee::MoveCardPrefix.data(),
                  incoming ? "incoming:" : "", type, enabled ? 1u : 0u);
    host.publish_text(host.userdata, field("card"), value);
    host.publish_text(host.userdata, field("name"), eevee::NameAt(names.moves, id, "Move"));
    const auto max_pp = entry.empty() ? 0 : entry[5] * (5 + std::min(pp_ups, 3u)) / 5;
    std::snprintf(value, sizeof(value), "%u / %u PP", pp, max_pp);
    host.publish_text(host.userdata, field("pp"), value);
}

unsigned PartyStatus(const State& state, const Member& member);

void PublishPartyCard(const State& state, const EdenDsmodHostApi& host, const Member& member,
                      const char* prefix, unsigned slot) {
    char key[56], value[48];
    const auto field = [&](const char* name) {
        std::snprintf(key, sizeof(key), "%s_%s_%u", prefix, name, slot);
        return key;
    };
    host.publish_text(host.userdata, field("name"), member.name.data());
    host.publish_i64(host.userdata, field("empty"), !member.max_hp);
    if (!member.max_hp)
        return;
    const auto status = PartyStatus(state, member);
    for (unsigned condition = 1; condition <= 6; ++condition) {
        std::snprintf(key, sizeof(key), "%s_status_%u_%u", prefix, condition, slot);
        host.publish_i64(host.userdata, key, status == condition);
    }
    std::snprintf(value, sizeof(value), "Lv. %u", member.level);
    host.publish_text(host.userdata, field("level"), value);
    const auto record = BattlePartyRecord(state, member);
    const auto hp = record ? std::min(static_cast<unsigned>(record >> 52), member.max_hp) : member.hp;
    std::snprintf(value, sizeof(value), "%u/%u", hp, member.max_hp);
    host.publish_text(host.userdata, field("hp_text"), value);
    const unsigned percent = hp ? std::max(1u, 100 * hp / member.max_hp) : 0;
    std::snprintf(value, sizeof(value), "%s%u", eevee::PartyHpPrefix.data(), percent);
    host.publish_text(host.userdata, field("hp_bar"), value);
    host.publish_i64(host.userdata, field("gender_male"), member.gender == 0);
    host.publish_i64(host.userdata, field("gender_female"), member.gender == 1);
    host.publish_text(host.userdata, field("icon"), member.icon.data());
    host.publish_i64(host.userdata, field("max_hp"), member.max_hp);
}

void CaptureCandyResult(State& state) {
    const auto& before = state.candy_before;
    const auto after = std::ranges::find_if(state.party, [&](const Member& member) {
        return member.address == before.address && member.record_seed == before.record_seed;
    });
    if (state.ready && before.address && after != state.party.end()) {
        state.candy_after = *after;
    }
}

void PublishBagActions(const State& state, const EdenDsmodHostApi& host) {
    const auto& bag = state.bag;
    const auto publish = [&](const char* key, int64_t value) { host.publish_i64(host.userdata, key, value); };
    const auto& after = state.candy_after;
    const auto& before = state.candy_before;
    publish("bag_candy_result", after.max_hp != 0);
    publish("bag_candy_evolved", after.max_hp &&
            (after.species != before.species || after.form != before.form));
    if (after.max_hp) {
        // Party records store Speed before Special Attack and Special Defense.
        const auto display_stats = [](const Member& member) {
            return std::array{member.max_hp, member.stats[0], member.stats[1],
                              member.stats[3], member.stats[4], member.stats[2]};
        };
        const auto values = display_stats(after);
        const auto previous = display_stats(before);
        const auto label = [&](const char* key, const char* value) {
            host.publish_text(host.userdata, key, value);
        };
        label("bag_candy_item", eevee::NameAt(bag.names, state.candy_result_item, "Candy"));
        label("bag_candy_icon", after.icon.data());
        label("bag_candy_name", after.name.data());
        char text[24];
        std::snprintf(text, sizeof(text), "Lv. %u", after.level);
        label("bag_candy_level", text);
        for (size_t i = 0; i < values.size(); ++i) {
            char key[32];
            std::snprintf(key, sizeof(key), "bag_candy_stat_%zu", i);
            std::snprintf(text, sizeof(text), "%u", values[i]);
            label(key, text);
            std::snprintf(key, sizeof(key), "bag_candy_gain_%zu", i);
            std::snprintf(text, sizeof(text), "%+d",
                          static_cast<int>(values[i]) - static_cast<int>(previous[i]));
            label(key, text);
        }
    }
    const bool menu = bag.action == eevee::BagAction::Menu;
    const bool use = bag.action == eevee::BagAction::Use;
    const bool learn_level_move = state.evolution_move && bag.target >= 0;
    const bool choose_move = learn_level_move || (use && bag.target >= 0 && bag.move_slot < 0);
    const auto tm_move = learn_level_move ? state.evolution_move :
        choose_move && !state.in_battle ? BagTmMove(bag) : 0;
    publish("bag_choose_move", choose_move);
    publish("bag_choose_level_move", learn_level_move);
    if (choose_move) {
        const auto& pokemon = state.party[bag.target];
        host.publish_text(host.userdata, "bag_move_prompt",
                          learn_level_move ? "Choose a move to replace" :
                          tm_move ? "Choose a move to replace" : "Choose a move");
        for (size_t i = 0; i < pokemon.moves.size(); ++i) {
            char suffix[8];
            std::snprintf(suffix, sizeof(suffix), "_%zu", i);
            const auto pp = BagMovePp(state, pokemon, i);
            PublishBagMoveCard(host, state.detail_text, pp == std::numeric_limits<unsigned>::max() ? 0 : pokemon.moves[i],
                               pp == std::numeric_limits<unsigned>::max() ? 0 : pp, pokemon.move_pp_ups[i],
                               learn_level_move ? pokemon.moves[i] != 0 : BagMoveAvailable(state, pokemon, i),
                               tm_move ? "bag_tm_current" : "bag_move", suffix);
        }
        if (tm_move) {
            const auto incoming = eevee::MoveData(state.detail_text.move_data, tm_move);
            const auto pp = incoming.empty() ? 0 : incoming[5];
            PublishBagMoveCard(host, state.detail_text, tm_move, pp, 0, true, "bag_new_move", "", true);
        }
    }
    const bool can_use = BagUseAvailable(state);
    host.publish_text(host.userdata, "bag_menu_use_text", BagTmMove(bag) ? "Teach" : "Use");
    const bool choosing_candy = use && bag.target < 0 && !state.candy_after.max_hp &&
        !state.in_battle && bag.selected == eevee::CandyBagPocket;
    for (size_t i = 0; i < state.party.size(); ++i) {
        const auto slot = state.battle_party_order[i];
        const auto& member = state.party[slot];
        const bool eligible = use && BagTargetAvailable(state, slot);
        char key[32];
        std::snprintf(key, sizeof(key), "bag_target_%zu", i);
        publish(key, eligible);
        std::snprintf(key, sizeof(key), "bag_target_disabled_%zu", i);
        publish(key, use && member.address && !eligible);
        const bool show_cost = choosing_candy && member.address;
        std::snprintf(key, sizeof(key), "bag_candy_cost_visible_%zu", i);
        publish(key, show_cost);
        if (show_cost) {
            const auto cost = BagCandyCost(bag, bag.source, member);
            char value[32];
            std::snprintf(key, sizeof(key), "bag_candy_cost_%zu", i);
            if (cost)
                std::snprintf(value, sizeof(value), "%u needed", cost);
            host.publish_text(host.userdata, key, cost ? value : "Unavailable");
        }
    }
    const bool can_swap = BagCanSwap(state);
    const auto popup = [&](const char* variant, bool visible) {
        char key[32];
        std::snprintf(key, sizeof(key), "bag_menu_%s_open", variant);
        publish(key, visible);
        std::snprintf(key, sizeof(key), "bag_menu_%s_anchor_0", variant);
        publish(key, visible);
    };
    popup("use", menu && can_use && !can_swap);
    popup("swap", menu && can_swap && !can_use);
    popup("both", menu && can_use && can_swap);
    popup("details", menu && !can_use && !can_swap);
    if (menu) {
        const int64_t scroll = host.get_i64 ? host.get_i64(host.userdata, "@scroll:bag_items", 0) : 0;
        const int64_t center = 124 + static_cast<int64_t>(bag.source_row) * 94 - scroll;
        const int64_t half_height = 53 + 49 * (int(can_use) + int(can_swap));
        publish("bag_menu_y", std::clamp<int64_t>(center - half_height, 65, 900 - 2 * half_height));
    }
    const bool choose_target = use && !choose_move && !state.evolution_item_active && !after.max_hp &&
        !(bag.target >= 0 && (bag.source.id == eevee::RareCandyId || eevee::IsEvolutionStone(bag.source.id)));
    const bool active_only = choose_target && state.in_battle &&
        BattleItemTargetFor(state, bag.source.id) == eevee::BattleItemTarget::Active;
    publish("bag_choose_target", choose_target && !active_only);
    publish("bag_target_sheet_hidden", !choose_target || active_only);
    publish("bag_choose_active", active_only);
    if (active_only) {
        for (unsigned i = 0; i < state.battle_active_members.size(); ++i) {
            const auto slot = BattleActivePartySlot(state, i);
            const bool present = slot < state.party.size();
            PublishPartyCard(state, host, present ? state.party[slot] : Member{}, "bag_active", i);
            const bool enabled = present && BagTargetAvailable(state, slot);
            char key[32];
            std::snprintf(key, sizeof(key), "bag_active_enabled_%u", i);
            publish(key, enabled);
            std::snprintf(key, sizeof(key), "bag_active_disabled_%u", i);
            publish(key, present && !enabled);
        }
    }
    if (use) {
        const std::string item = eevee::NameAt(bag.names, bag.source.id, "Item");
        const auto label = item + " \xC3\x97" + std::to_string(bag.source.count);
        host.publish_text(host.userdata, "bag_action_item", label.c_str());
    }
}

EdenDsmodBool PartyAction(void* instance, const char* action, int64_t slot) {
    if (!action)
        return false;
    auto& state = *static_cast<State*>(instance);
    const std::string_view name(action);
    if (name == "map_show_info") {
        // The manifest packs the location and panel side above two 11-bit tile coordinates.
        const auto place_and_side = slot >> 22;
        if (!state.map.configured || slot < 0 ||
            place_and_side / 2 >= static_cast<int64_t>(state.map.places.size()))
            return false;
        state.map.info_place = static_cast<int>(place_and_side / 2);
        state.map.info_on_left = place_and_side % 2 != 0;
        state.map.info_cursor = {static_cast<int>((slot >> 11) & 0x7ff),
                                 static_cast<int>(slot & 0x7ff)};
        return true;
    }
    if (name == "map_keep_info")
        return true;
    if (name == "map_hide_info") {
        state.map.info_place = -1;
        return true;
    }
    if (name == "advance_message") {
        const auto& mailbox = state.battle_mailbox;
        uint32_t token{};
        if (state.message_token && Clock::now() - state.message_sampled < MessageFreshness &&
            mailbox.load_u32 && mailbox.store_u32 &&
            mailbox.load_u32(mailbox.userdata, MessageTokenMailbox, &token) && token)
            mailbox.store_u32(mailbox.userdata, MessageRequestMailbox, token);
        return true;
    }
    if (name == "bag_detail_apply") {
        if (!state.was_item_details || (state.bag.action != eevee::BagAction::Menu && state.bag.action != eevee::BagAction::Closed))
            return false;
        state.bag.action = eevee::BagAction::Menu;
        const bool accepted = state.in_catch ? PartyAction(instance, "catch_bag_apply", 0) :
            HandleBagAction(state, "bag_use", 0);
        state.return_from_item_details = false;
        return accepted;
    }
    if (name == "catch_bag_item" || name == "catch_bag_apply") {
        auto& bag = state.bag;
        if (!state.in_catch || !bag.ready)
            return false;
        if (name == "catch_bag_item") {
            const auto* item = slot < 0 ? nullptr : eevee::CatchBagRow(bag, static_cast<size_t>(slot));
            if (!item) {
                bag.Close();
                return false;
            }
            bag.source = *item;
            bag.source_row = static_cast<size_t>(slot);
            bag.action = eevee::BagAction::Menu;
            return true;
        }
        if (Clock::now() - state.catch_last_tick >= MessageFreshness)
            return false;
        const auto* item = eevee::CatchBagRow(bag, bag.source_row);
        const auto& mailbox = state.battle_mailbox;
        if (bag.action != eevee::BagAction::Menu || !item || item->id != bag.source.id ||
            !CatchBagActionAvailable(state, *item) || !mailbox.store_u32 || !mailbox.store_u32(mailbox.userdata, 3864, 0) ||
            !mailbox.store_u32(mailbox.userdata, 3852, item->id) ||
            !state.commands.Submit(mailbox, eevee::CommandKind::CatchItem, state.catch_tick, 0))
            return false;
        state.catch_item_tick = state.catch_tick;
        state.catch_item_id = item->id;
        state.catch_item_expires = Clock::now() + std::chrono::seconds(6);
        bag.Close();
        return true;
    }
    if (name == "catch_menu") {
        return slot >= 0 && slot <= 3 && state.in_catch && state.catch_ready &&
               Clock::now() - state.catch_last_tick < MessageFreshness &&
               state.commands.Submit(state.battle_mailbox, eevee::CommandKind::CatchMenu,
                                     state.catch_tick, static_cast<uint8_t>(slot));
    }
    if (name == "battle_bag_select" && state.in_battle && slot >= 0 &&
        eevee::IsBattleBagPocket(static_cast<size_t>(slot))) {
        state.bag.Close();
        state.bag.battle_selected = static_cast<size_t>(slot);
        return true;
    }
    if (name.starts_with("bag_"))
        return HandleBagAction(state, name, slot);
    if ((state.party_swap_target >= 0 || state.evolution_item_active) && name.starts_with("party_"))
        return false;
    if (name == "party_close") {
        state.popup = Popup::Closed;
        state.selected = 0;
        state.party_swap_source = -1;
        state.party_swap_target = -1;
        return true;
    }
    if (name == "party_leave_details" && state.popup == Popup::Details && slot >= 1) {
        state.popup = Popup::Closed;
        state.selected = 0;
        state.details_tab = slot;
        return true;
    }
    auto& draft = state.double_draft;
    const auto submit_target = [&](int move_slot, uint32_t move, unsigned target) {
        const auto expires = Clock::now() + std::chrono::seconds(3);
        draft.token = ((target + 1) << 24) | (draft.actor << 16) | move;
        draft.expires = expires;
        draft.targets = 0;
        state.battle_choice = {move_slot, move, 0, expires};
        return true;
    };
    if (name == "battle_draft_back") {
        if (!draft.targets || draft.token)
            return false;
        draft.move_slot = -1;
        draft.targets = 0;
        return true;
    }
    if (name == "battle_choose_target") {
        if (draft.available && draft.targets && !draft.token) {
            if (slot < 0 || slot >= 4 || !(draft.targets & (1u << slot)) ||
                state.commands.Pending() || state.battle_choice.slot >= 0)
                return false;
            return submit_target(draft.move_slot, draft.move, static_cast<unsigned>(slot));
        }
        return state.in_battle && slot >= 0 && slot < 4 &&
               (state.battle_targets & (1u << slot)) &&
               Clock::now() - state.battle_target_sampled < MessageFreshness &&
               state.commands.Submit(state.battle_mailbox, eevee::CommandKind::BattleTarget,
                                     state.battle_target_tick, static_cast<uint8_t>(slot));
    }
    if (name == "battle_choose_move") {
        if (slot < 0 || slot >= 4 || !(state.battle_skill_usable & (1u << slot)) ||
            state.battle_choice.slot >= 0 || state.battle_switch.slot >= 0 || state.commands.Pending())
            return false;
        if (draft.available) {
            const auto move = state.battle_displayed_moves[slot];
            const int targets = DoubleMoveTargets(eevee::MoveData(state.detail_text.move_data, move), move, draft.actor);
            if (targets < 0 || draft.token)
                return false;
            if (targets == GroupTargetConfirmation)
                return submit_target(static_cast<int>(slot), move, NativeGroupTarget);
            for (unsigned target = 0; target < draft.battlers.size(); ++target) {
                if ((targets & (1u << target)) && (draft.battlers[target] >> 48))
                    draft.targets |= 1u << target;
            }
            if (targets) {
                draft.move_slot = static_cast<int>(slot);
                draft.move = move;
                return draft.targets != 0;
            }
        }
        state.battle_choice = {static_cast<int>(slot), state.battle_displayed_moves[slot],
                               0, Clock::now() + std::chrono::seconds(3)};
        return true;
    }
    if (name == "battle_clear") {
        state.opponent_types = {-1, -1};
        return true;
    }
    if (name == "battle_type" && slot >= 0 && slot < 18) {
        auto& [first, second] = state.opponent_types;
        const auto type = static_cast<int>(slot);
        if (first == type) {
            first = second;
            second = -1;
        } else if (second == type) {
            second = -1;
        } else if (first < 0) {
            first = type;
        } else {
            second = type;
        }
        return true;
    }
    if (name == "battle_member" && state.ready && slot >= 0 &&
        static_cast<size_t>(slot) < state.party.size() && state.party[slot].address) {
        state.battle_member = static_cast<size_t>(slot);
        return true;
    }
    if (!state.ready || (state.swap.destination >= 0 && name.starts_with("party_")))
        return false;
    if (name == "party_menu" && slot >= 0 && static_cast<size_t>(slot) < state.party.size()) {
        slot = state.battle_party_order[slot];
        const auto& member = state.party[static_cast<size_t>(slot)];
        if (!member.address)
            return false;
        if (state.party_swap_source >= 0) {
            if (state.party_swap_target >= 0)
                return false;
            if (slot == state.party_swap_source) {
                state.party_swap_source = -1;
                state.selected = 0;
            } else {
                state.party_swap_target = static_cast<int>(slot);
                state.party_swap_target_address = member.address;
                state.party_swap_target_seed = member.record_seed;
            }
            return true;
        }
        state.selected = member.address;
        state.popup = Popup::Menu;
        return true;
    }
    if (name == "battle_switch_pokemon" && state.in_battle && state.popup == Popup::Menu) {
        const auto* member = SelectedMember(state);
        if (!member || !CanBattleSwitch(state, *member) || state.battle_switch.slot >= 0)
            return false;
        if (state.battle_forced_switch) {
            const auto now = Clock::now();
            const auto& mailbox = state.battle_mailbox;
            if (now - state.battle_forced_sampled >= MessageFreshness || !mailbox.store_u32 ||
                state.commands.Pending() || !mailbox.store_u32(mailbox.userdata, 264, member->record_seed) ||
                !mailbox.store_u32(mailbox.userdata, 272, member->species) ||
                !state.commands.Submit(mailbox, eevee::CommandKind::ForcedSwitch, state.battle_forced_tick,
                                       static_cast<uint8_t>(member - state.party.data())))
                return false;
            state.popup = Popup::Closed;
            state.selected = 0;
            state.battle_forced_expires = now + std::chrono::seconds(4);
            state.toasts.Push(std::string("Switched to ") + member->name.data() + ".");
            return true;
        }
        state.popup = Popup::Closed;
        state.selected = 0;
        if (!state.battle_switch_ready ||
            state.commands.Pending() || state.battle_choice.slot >= 0) {
            state.toasts.Push("That party member cannot switch in now.");
            return true;
        }
        state.battle_switch = {static_cast<int>(member - state.party.data()), member->address,
                               member->record_seed, state.battle_switch_actor, 0, Clock::now() + std::chrono::seconds(3)};
        return true;
    }
    if (name == "party_toggle_follower" && !state.in_battle && state.popup == Popup::Menu) {
        const auto* member = SelectedMember(state);
        if (!member || !state.follower_known || state.follower_request >= 0)
            return false;
        state.follower_request = static_cast<int>(member - state.party.data());
        state.follower_expected = state.follower;
        state.follower_member = member->address;
        state.follower_seed = member->record_seed;
        state.popup = Popup::Closed;
        state.selected = 0;
        return true;
    }
    if (name == "party_swap_pokemon" && !state.in_battle && state.popup == Popup::Menu) {
        const auto* member = SelectedMember(state);
        if (!member)
            return false;
        state.popup = Popup::Closed;
        if (!state.writer.write_batch ||
            std::ranges::count_if(state.party, [](const Member& entry) { return entry.address != 0; }) < 2) {
            state.selected = 0;
            state.toasts.Push("You need two available Pok\u00e9mon to swap party slots.");
        } else {
            state.party_swap_source = static_cast<int>(member - state.party.data());
            state.party_swap_seed = member->record_seed;
            state.toasts.Push("Tap another Pok\u00e9mon to swap them, or tap the same card to cancel.");
        }
        return true;
    }
    if (name == "party_show_details" && state.popup == Popup::Menu && SelectedMember(state)) {
        state.popup = Popup::Details;
        state.detail_move = -1;
        state.swap = {};
        return true;
    }
    if (state.popup == Popup::Details) {
        const auto* member = SelectedMember(state);
        if (member && name == "party_inspect_move" && slot >= 0 &&
            static_cast<size_t>(slot) < member->moves.size() && member->moves[slot]) {
            if (state.swap.destination >= 0)
                return false;
            if (state.swap.source >= 0 && slot != state.swap.source) {
                state.swap.destination = slot;
                return true;
            }
            state.detail_move = state.detail_move == slot && state.swap.source < 0 ? -1 : slot;
            state.swap = {};
            return true;
        }
        if (name == "party_move_swap" && !state.in_battle && member && state.detail_move >= 0 &&
            member->moves[state.detail_move]) {
            if (state.swap.destination >= 0)
                return false;
            if (state.swap.source >= 0) {
                state.swap = {};
            } else if (!state.writer.write_batch) {
                state.toasts.Push("Live move swapping is unavailable on this Eden Duo runtime.");
            } else if (std::ranges::count_if(member->moves, [](unsigned move) { return move != 0; }) < 2) {
                state.toasts.Push("This Pok\u00e9mon has only one move.");
            } else {
                state.toasts.Push("Tap another move to swap the two moves.");
                state.swap.source = state.detail_move;
                state.swap.seed = member->record_seed;
                state.swap.moves = member->moves;
            }
            return true;
        }
        if (name == "party_show_stats") {
            state.detail_move = -1;
            state.swap = {};
            return true;
        }
    }
    return false;
}

void PublishMoveDetails(const EdenDsmodHostApi& host, const eevee::DetailsText& names,
                        unsigned move, std::span<const uint8_t> entry, const char* prefix,
                        const char* suffix) {
    char key[64], value[16];
    const auto field = [&](const char* name) {
        std::snprintf(key, sizeof(key), "%s_%s%s", prefix, name, suffix);
        return key;
    };

    for (unsigned category = 0; category < 3; ++category) {
        char name[16];
        std::snprintf(name, sizeof(name), "category_%u", category);
        host.publish_i64(host.userdata, field(name), !entry.empty() && entry[2] == category);
    }
    if (!move)
        return;

    host.publish_text(host.userdata, field("description"),
                      eevee::NameAt(names.move_descriptions, move, "Description unavailable"));
    const char* power = "-";
    if (!entry.empty() && entry[3]) {
        std::snprintf(value, sizeof(value), "%u", static_cast<unsigned>(entry[3]));
        power = value;
    }
    host.publish_text(host.userdata, field("power"), power);
    const char* accuracy = "-";
    if (!entry.empty() && entry[4]) {
        std::snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(entry[4]));
        accuracy = value;
    }
    host.publish_text(host.userdata, field("accuracy"), accuracy);
}

unsigned PartyStatus(const State& state, const Member& member) {
    if (const auto record = BattlePartyRecord(state, member))
        return static_cast<unsigned>((record >> 48) & 0xf);
    return member.hp ? member.status : 6;
}

void PublishPopup(State& state, const EdenDsmodHostApi& host) {
    if (state.popup == Popup::Closed)
        return;
    const auto* member = SelectedMember(state);
    if (!member) {
        if (state.popup == Popup::Details)
            state.details_tab = state.in_battle ? 3 : 1;
        state.popup = Popup::Closed;
        state.selected = 0;
        return;
    }
    const auto text = [&](const char* key, const char* value) {
        host.publish_text(host.userdata, key, value);
    };
    if (state.popup == Popup::Menu) {
        char anchor[32];
        const char* menu = state.in_battle && !CanBattleSwitch(state, *member) ? "party_details_menu" : "party_menu";
        const auto position = std::ranges::find(state.battle_party_order,
                                                static_cast<size_t>(member - state.party.data()));
        std::snprintf(anchor, sizeof(anchor), "%s_anchor_%td", menu, position - state.battle_party_order.begin());
        host.publish_i64(host.userdata, "party_menu_open", 1);
        host.publish_i64(host.userdata, anchor, 1);
        if (!state.in_battle) {
            const auto slot = static_cast<size_t>(member - state.party.data());
            text("party_follower_command", state.follower_known && state.follower == slot
                ? "Return to Ball" : "Take Out of Ball");
        }
        return;
    }
    host.publish_i64(host.userdata, state.in_battle ? "battle_pokemon_details_open" : "party_details_open", 1);
    const auto& names = state.detail_text;
    text("party_detail_species", eevee::NameAt(names.species, member->species, member->name.data()));
    text("party_detail_display_name", member->name.data());
    text("party_detail_sprite", member->icon.data());
    const auto status = PartyStatus(state, *member);
    for (unsigned condition = 1; condition <= 6; ++condition) {
        char key[32];
        std::snprintf(key, sizeof(key), "party_detail_status_%u", condition);
        host.publish_i64(host.userdata, key, status == condition);
    }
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
        if (state.swap.source >= 0)
            host.publish_i64(host.userdata, "party_move_swap_armed", 1);
        std::snprintf(value, sizeof(value), "%s%u,%u", eevee::MoveInfoPrefix.data(), type, index);
        text("party_move_info_panel", value);
        PublishMoveDetails(host, names, move, entry, "party_move_info", "");
    } else {
        state.detail_move = -1;
        state.swap = {};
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

void PublishBattle(State& state, const EdenDsmodHostApi& host) {
    char key[48];
    for (int type : state.opponent_types) {
        if (type < 0)
            continue;
        std::snprintf(key, sizeof(key), "battle_type_selected_%d", type);
        host.publish_i64(host.userdata, key, 1);
    }
    if (!state.ready)
        return;
    if (!state.party[state.battle_member].address) {
        const auto member = std::ranges::find_if(state.party, [](const Member& m) { return m.address; });
        if (member == state.party.end())
            return;
        state.battle_member = static_cast<size_t>(member - state.party.begin());
    }
    const auto now = Clock::now();
    if (now >= state.next_text_read) {
        state.next_text_read = now + std::chrono::seconds(1);
        try {
            eevee::LoadDetailsText(host, state.detail_text);
        } catch (...) {
            // Keep publishing numeric fields while a game text file is unavailable.
        }
    }
    const auto& member = state.party[state.battle_member];
    const auto& names = state.detail_text;
    const auto [first, second] = state.opponent_types;
    host.publish_i64(host.userdata, "battle_party_available", 1);
    std::snprintf(key, sizeof(key), "battle_member_selected_%zu", state.battle_member);
    host.publish_i64(host.userdata, key, 1);
    for (size_t i = 0; i < member.moves.size(); ++i) {
        const auto move = member.moves[i];
        if (!move)
            continue;
        const auto text = [&](const char* field, const char* value) {
            std::snprintf(key, sizeof(key), "battle_move_%s_%zu", field, i);
            host.publish_text(host.userdata, key, value);
        };
        const auto entry = eevee::MoveData(names.move_data, move);
        char fallback[24];
        std::snprintf(fallback, sizeof(fallback), "Move #%u", move);
        text("name", eevee::NameAt(names.moves, move, fallback));
        text("type", entry.empty() ? "-" : eevee::NameAt(names.types, entry[0]));
        const int factor = entry.empty() || entry[2] == 0 ? -1 :
                           za::TypeMatchup(entry[0], first, second);
        const char* matchup = "-";
        switch (factor) {
        case 0: matchup = "Immune"; break;
        case 1: matchup = "0.25x"; break;
        case 2: matchup = "0.5x"; break;
        case 4: matchup = "1x"; break;
        case 8: matchup = "2x"; break;
        case 16: matchup = "4x"; break;
        }
        text("factor", matchup);
        std::snprintf(key, sizeof(key), "battle_move_available_%zu", i);
        host.publish_i64(host.userdata, key, 1);
    }
}

bool PublishBattleControls(State& state, const EdenDsmodHostApi& host, Clock::time_point now) {
    const auto& mailbox = state.battle_mailbox;
    uint32_t scene{};
    const bool attached = mailbox.load_u32 && mailbox.load_u32(mailbox.userdata, 188, &scene);
    if (!state.battle_mailbox_logged) {
        state.battle_mailbox_logged = true;
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, attached ? "Eevee Battle: guest mailbox attached"
                                                             : "Eevee Battle: guest mailbox unavailable");
    }
    const char* current_page = host.get_text ? host.get_text(host.userdata, "__page") : nullptr;
    const auto page = BagParentPage(current_page ? current_page : "");
    constexpr std::array battle_pages{"battle", "battle_fight", "battle_pokemon", "battle_item"};
    constexpr std::array field_pages{"party", "box", "pokedex", "bag", "map", "trainer", "exclusives"};
    const bool on_battle_party = page == "battle_pokemon" || page == "battle_pokemon_details";
    const bool on_battle_page = on_battle_party || page == "battle_matchups" ||
                                std::ranges::find(battle_pages, page) != battle_pages.end();
    const bool in_battle = attached && scene == 1;
    uint32_t capture_active{};
    const bool in_catch = attached && mailbox.load_u32(mailbox.userdata, 3848, &capture_active) &&
                          capture_active;
    uint64_t encounter_owner{};
    const bool encounter_visible = in_catch || (attached && mailbox.load_u64 &&
        mailbox.load_u64(mailbox.userdata, 3904, &encounter_owner) && encounter_owner);
    if (encounter_visible != state.encounter_visible) {
        state.encounter_visible = encounter_visible;
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, encounter_visible ? "Eevee Catch: showing Encounter"
                                                                    : "Eevee Catch: restoring field tabs");
    }
    if (in_catch != state.in_catch) {
        state.in_catch = in_catch;
        state.catch_last_tick = {};
        state.catch_aim_page = false;
        state.catch_enter_pending = false;
        state.catch_leave_pending = false;
        state.catch_page_aimed = false;
        state.bag.Close();
        state.popup = Popup::Closed;
        state.selected = 0;
        if (in_catch && !state.in_battle) {
            const auto field = std::ranges::find(field_pages, page);
            state.field_return_page = field == field_pages.end() ? 5 : 5 + static_cast<int>(field - field_pages.begin());
        }
    }
    state.catch_selected_ball = 0;
    if (in_catch && mailbox.load_u32)
        mailbox.load_u32(mailbox.userdata, eevee::CatchSelectedBallMailbox, &state.catch_selected_ball);
    uint32_t catch_tick{}, catch_ready{};
    const bool catch_attached = in_catch &&
        mailbox.load_u32(mailbox.userdata, 3840, &catch_tick) &&
        mailbox.load_u32(mailbox.userdata, 3844, &catch_ready);
    if (catch_attached && catch_tick != state.catch_tick) {
        state.catch_tick = catch_tick;
        state.catch_last_tick = now;
    }
    const bool catch_fresh = catch_attached && state.catch_last_tick != Clock::time_point{} &&
                             now - state.catch_last_tick < MessageFreshness;
    uint8_t catch_choice{};
    constexpr auto catch_command = eevee::CommandKind::CatchMenu;
    const auto catch_result = state.commands.Poll(mailbox, catch_command, catch_tick, catch_fresh, catch_choice);
    uint8_t catch_item{};
    const auto item_result = state.commands.Poll(mailbox, eevee::CommandKind::CatchItem, state.catch_item_tick,
                                                in_catch && now < state.catch_item_expires, catch_item);
    if (item_result == eevee::CommandResult::Accepted) {
        if (state.was_item_details)
            state.return_from_item_details = true;
        if (eevee::IsCatchBall(state.catch_item_id))
            state.toasts.Push("Switched Pok\u00e9 Balls.");
        else
            state.toasts.Push(UsedItemMessage(eevee::NameAt(state.bag.names, state.catch_item_id, "Berry")));
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, "Eevee Catch: submitted native item choice");
    } else if (item_result == eevee::CommandResult::Expired && in_catch) {
        state.toasts.Push("The game could not use that item.");
        uint32_t stage{};
        mailbox.load_u32(mailbox.userdata, 3864, &stage);
        char message[64];
        std::snprintf(message, sizeof(message), "Eevee Catch: item choice timed out in stage %u", stage);
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, message);
    }
    if (catch_result == eevee::CommandResult::Accepted)
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, "Eevee Catch: submitted native menu choice");
    if (catch_fresh && catch_ready == 1 && !state.catch_ready)
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, "Eevee Catch: menu ready");
    const bool catch_aiming = catch_fresh && catch_ready == 2;
    const bool enter_aim = catch_aiming && !state.catch_aiming;
    state.catch_aiming = catch_aiming;
    state.catch_ready = catch_fresh && catch_ready == 1;
    const bool aim_page = in_catch && page == "wild_catch_throw";
    if (aim_page != state.catch_aim_page) {
        state.catch_aim_page = aim_page;
        state.catch_enter_pending = aim_page;
        state.catch_leave_pending = !aim_page && in_catch && !state.catch_ready;
        state.catch_page_aimed = false;
    }
    state.catch_page_aimed |= aim_page && catch_aiming;
    if (catch_aiming || (catch_result == eevee::CommandResult::Accepted && catch_choice == 0))
        state.catch_enter_pending = false;
    if (state.catch_ready)
        state.catch_leave_pending = false;
    if (state.catch_enter_pending && state.catch_ready && !state.commands.Pending())
        state.commands.Submit(mailbox, catch_command, catch_tick, 0);
    host.publish_i64(host.userdata, "catch_cancel_aim", state.catch_leave_pending && catch_aiming);
    host.publish_i64(host.userdata, "catch_throw_ready", aim_page && catch_aiming && !state.commands.Pending());
    host.publish_i64(host.userdata, "catch_menu_ready", state.catch_ready && !state.commands.Pending());
    if (in_battle != state.in_battle) {
        state.in_battle = in_battle;
        state.bag.Close();
        state.popup = Popup::Closed;
        state.selected = 0;
        state.details_tab = 0;
        state.party_swap_source = -1;
        state.party_swap_target = -1;
        state.swap = {};
        if (in_battle) {
            state.bag.battle_selected = eevee::MedicineBagPocket;
            const auto field = std::ranges::find(field_pages, page);
            state.field_return_page = field == field_pages.end() ? 5 : 5 + static_cast<int>(field - field_pages.begin());
        }
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, in_battle ? "Eevee Battle: showing battle tabs"
                                                            : "Eevee Battle: restoring field tabs");
    }
    if (in_battle && !on_battle_party) {
        state.popup = Popup::Closed;
        state.selected = 0;
    }
    uint32_t skill_tick{}, skill_phase{}, trainer{}, eligible{}, move_count{};
    const bool skill_attached = attached &&
        mailbox.load_u32(mailbox.userdata, 80, &skill_tick) &&
        mailbox.load_u32(mailbox.userdata, 84, &trainer) && trainer &&
        mailbox.load_u32(mailbox.userdata, 44, &skill_phase) && skill_phase == 3 &&
        mailbox.load_u32(mailbox.userdata, 40, &move_count) && move_count <= 4 &&
        mailbox.load_u32(mailbox.userdata, 88, &eligible);
    if (skill_attached && skill_tick != state.battle_skill_tick) {
        state.battle_skill_tick = skill_tick;
        state.battle_skill_last_tick = now;
    }
    const bool on_fight = page == "battle_fight";
    const bool fresh_skill = skill_attached && state.battle_skill_last_tick != Clock::time_point{} &&
                             now - state.battle_skill_last_tick < std::chrono::milliseconds(150);
    const bool skill_open = in_battle && on_fight && fresh_skill;
    uint32_t command_tick{};
    const bool command_attached = attached && mailbox.load_u32(mailbox.userdata, 0, &command_tick);
    if (command_attached && command_tick != state.battle_command_tick) {
        state.battle_command_tick = command_tick;
        state.battle_command_last_tick = now;
    }
    const bool command_ready = in_battle && command_attached &&
        state.battle_command_last_tick != Clock::time_point{} &&
        now - state.battle_command_last_tick < std::chrono::milliseconds(150);

    uint32_t target_tick{}, target_mask{};
    const bool target_attached = in_battle &&
        mailbox.load_u32(mailbox.userdata, 3936, &target_tick) &&
        mailbox.load_u32(mailbox.userdata, 3940, &target_mask);
    if (target_attached && target_tick != state.battle_target_tick) {
        state.battle_target_tick = target_tick;
        state.battle_target_sampled = now;
    }
    const bool target_ready = target_attached && target_mask &&
                              now - state.battle_target_sampled < MessageFreshness;
    uint32_t forced_tick{}, forced_mask{};
    if (in_battle && mailbox.load_u32(mailbox.userdata, 4040, &forced_tick) &&
        mailbox.load_u32(mailbox.userdata, 4044, &forced_mask) && forced_tick != state.battle_forced_tick) {
        state.battle_forced_tick = forced_tick;
        state.battle_forced_sampled = now;
    }
    state.battle_forced_switch = in_battle && forced_mask &&
                                now - state.battle_forced_sampled < MessageFreshness;
    state.battle_forced_mask = state.battle_forced_switch ? forced_mask : 0;
    state.battle_forced_return = in_battle && (state.battle_forced_return || state.battle_forced_switch);
    uint8_t forced_slot{};
    const auto forced_result = state.commands.Poll(mailbox, eevee::CommandKind::ForcedSwitch,
        forced_tick, in_battle && now < state.battle_forced_expires, forced_slot);
    if (forced_result == eevee::CommandResult::Accepted) {
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, "Eevee Pokemon: submitted forced replacement");
    } else if (forced_result == eevee::CommandResult::Expired) {
        mailbox.store_u64(mailbox.userdata, 4064, 0);
        state.toasts.Push("Use the game picker to choose a replacement.");
    }
    const bool forced_locked = state.battle_forced_switch || state.commands.Pending(eevee::CommandKind::ForcedSwitch);
    host.publish_i64(host.userdata, "battle_forced_switch", forced_locked);

    uint32_t command_open{}, trainer_mode{};
    const bool command_interactive = command_ready &&
        now - state.battle_command_last_tick < MessageFreshness &&
        mailbox.load_u32(mailbox.userdata, BattleCommandOpenMailbox, &command_open) && command_open;
    if (command_ready)
        mailbox.load_u32(mailbox.userdata, 84, &trainer_mode);
    uint32_t snapshot_before{}, snapshot_after{}, double_format{};
    std::array<uint64_t, 4> battlers{};
    std::array<uint32_t, 2> active_seeds{};
    bool stable_battlers = command_interactive &&
        mailbox.load_u32(mailbox.userdata, 4032, &snapshot_before) && !(snapshot_before & 1) &&
        mailbox.load_u32(mailbox.userdata, 4036, &double_format);
    if (stable_battlers && double_format) {
        for (unsigned i = 0; stable_battlers && i < battlers.size(); ++i)
            stable_battlers = mailbox.load_u64(mailbox.userdata, 3952 + i * 16, &battlers[i]);
        for (unsigned i = 0; stable_battlers && i < active_seeds.size(); ++i)
            stable_battlers = mailbox.load_u32(mailbox.userdata, 3960 + i * 32, &active_seeds[i]);
    }
    stable_battlers = stable_battlers && mailbox.load_u32(mailbox.userdata, 4032, &snapshot_after) &&
                      snapshot_before == snapshot_after;
    auto& draft = state.double_draft;
    if (!draft.token) {
        if (!on_fight || !command_interactive || !trainer_mode || fresh_skill || target_ready) {
            draft = {};
        } else if (stable_battlers && double_format) {
            if (draft.available && (draft.battlers != battlers || draft.actor != trainer_mode - 1))
                draft = {};
            draft.actor = trainer_mode - 1;
            draft.available = (battlers[2 * draft.actor] >> 48) != 0;
            draft.battlers = battlers;
        } else if (stable_battlers) {
            draft = {};
        }
    }
    const bool draft_target = draft.available && draft.targets && !draft.token;
    state.battle_targets = target_ready ? target_mask : 0;
    host.publish_i64(host.userdata, "battle_target_ready", target_ready || draft_target);
    host.publish_i64(host.userdata, "battle_target_native", target_ready);
    host.publish_i64(host.userdata, "battle_target_draft", draft_target);
    host.publish_i64(host.userdata, "battle_can_revert", command_interactive && trainer_mode == 2 && !draft.token);
    uint8_t argument{};
    const auto target_result = state.commands.Poll(mailbox, eevee::CommandKind::BattleTarget,
                                                  target_tick, target_ready, argument);
    if (target_ready || draft_target) {
        constexpr std::array target_slots{3u, 1u, 0u, 2u};
        for (unsigned card = 0; card < target_slots.size(); ++card) {
            const auto slot = target_slots[card];
            const bool enabled = ((draft_target ? draft.targets : state.battle_targets) & (1u << slot)) &&
                                 !state.commands.Pending() && !draft.token;
            char key[48];
            const auto number = [&](const char* field, unsigned value) {
                std::snprintf(key, sizeof(key), "battle_target_%s_%u", field, card);
                host.publish_i64(host.userdata, key, value);
            };
            const auto text = [&](const char* field, const char* value) {
                std::snprintf(key, sizeof(key), "battle_target_%s_%u", field, card);
                host.publish_text(host.userdata, key, value);
            };
            number("enabled", enabled);
            uint64_t record{};
            uint32_t seed{};
            const auto offset = 3952 + slot * 16;
            mailbox.load_u64(mailbox.userdata, offset, &record);
            mailbox.load_u32(mailbox.userdata, offset + 8, &seed);
            const unsigned species = record & 0xffff;
            const unsigned max_hp = (record >> 32) & 0xffff;
            const unsigned hp = std::min(static_cast<unsigned>(record >> 48), max_hp);
            const bool ally = (slot & 1) == 0;
            const auto member = std::ranges::find_if(state.party, [&](const auto& candidate) {
                return ally && candidate.species == species && candidate.record_seed == seed;
            });
            text("level", ally ? "Ally" : "Opponent");
            text("name", member != state.party.end() ? member->name.data() :
                eevee::NameAt(state.detail_text.species, species, ally ? "Ally" : "Opponent"));
            char value[48];
            std::snprintf(value, sizeof(value), "module:eevee:%03u_00m", species);
            text("icon", member != state.party.end() ? member->icon.data() : value);
            if (max_hp) {
                std::snprintf(value, sizeof(value), "%u/%u", hp, max_hp);
                text("hp_text", value);
                const auto percent = hp ? std::max(1u, 100 * hp / max_hp) : 0;
                std::snprintf(value, sizeof(value), "%s%u", eevee::PartyHpPrefix.data(), percent);
                text("hp_bar", value);
            } else {
                text("hp_text", "");
                text("hp_bar", "");
            }
            number("max_hp", species != 0 || enabled);
            number("disabled", !enabled);
        }
    }
    auto& switch_choice = state.battle_switch;
    if (!in_battle || stable_battlers)
        state.battle_double_format = in_battle && double_format;
    state.battle_switch_actor = trainer_mode;
    state.battle_reserved_switch_slot = 0;
    if (command_interactive && trainer_mode == 2)
        mailbox.load_u32(mailbox.userdata, 4088, &state.battle_reserved_switch_slot);
    state.battle_switch_ready = command_interactive && !fresh_skill && trainer_mode && !draft.token && stable_battlers;
    host.publish_i64(host.userdata, "battle_second_choice",
                     page == "battle" && command_ready && trainer_mode == 2 && !target_ready);
    uint64_t active{};
    if (!in_battle)
        state.battle_active_icon.fill(0);
    else if (command_ready && trainer_mode && mailbox.load_u64(mailbox.userdata, 4016, &active) && (active >> 32)) {
        const auto member = std::ranges::find_if(state.party, [&](const auto& candidate) {
            return candidate.record_seed == static_cast<uint32_t>(active) && candidate.species == (active >> 32);
        });
        if (member != state.party.end())
            std::snprintf(state.battle_active_icon.data(), state.battle_active_icon.size(), "%s", member->icon.data());
    }
    if (!in_battle) {
        state.battle_active_members = {};
    } else if (stable_battlers && double_format) {
        for (unsigned slot = 0; slot < state.battle_active_members.size(); ++slot)
            state.battle_active_members[slot] = ((battlers[2 * slot] & 0xffff) << 32) | active_seeds[slot];
    } else if (stable_battlers && active) {
        state.battle_active_members = {active, 0};
    } else {
        state.battle_switch_ready = false;
    }
    const bool show_active = page == "battle" && state.battle_active_icon[0];
    host.publish_i64(host.userdata, "battle_active_visible", show_active);
    if (show_active) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
        const auto phase = elapsed.count() % 820;
        const auto lift = (phase < 520) ? (112 * phase * (520 - phase) / (520 * 520)) : 0;
        host.publish_i64(host.userdata, "battle_active_bounce", -lift);
        host.publish_text(host.userdata, "battle_active_icon", state.battle_active_icon.data());
    }
    bool switch_fresh = in_battle && switch_choice.slot >= 0 && now < switch_choice.expires;
    uint64_t rejected{};
    if (switch_choice.tick && mailbox.load_u64 && mailbox.load_u64(mailbox.userdata, 256, &rejected) &&
        rejected == ((uint64_t{switch_choice.tick} << 32) |
                     static_cast<uint32_t>(eevee::CommandKind::BattleSwitch) |
                     static_cast<unsigned>(switch_choice.slot + 1)))
        switch_fresh = false;
    const auto switch_result = state.commands.Poll(mailbox, eevee::CommandKind::BattleSwitch,
                                                   switch_choice.tick, switch_fresh, argument);
    const bool switched = switch_result == eevee::CommandResult::Accepted;
    if (switched) {
        switch_choice = {};
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO,
                 "Eevee Pokemon: submitted switch without opening the menu");
    } else if (switch_choice.slot >= 0) {
        if (!switch_fresh) {
            if (mailbox.store_u64)
                mailbox.store_u64(mailbox.userdata, 240, 0);
            switch_choice = {};
            if (in_battle)
                state.toasts.Push("That party member cannot switch in now.");
        } else if (!switch_choice.tick && on_battle_party && state.battle_switch_ready) {
            const auto& member = state.party[static_cast<size_t>(switch_choice.slot)];
            if (!state.ready || member.address != switch_choice.address ||
                member.record_seed != switch_choice.seed || switch_choice.actor != trainer_mode ||
                !CanBattleSwitch(state, member)) {
                switch_choice = {};
                state.toasts.Push("That party member cannot switch in now.");
            } else if (mailbox.store_u64 && mailbox.store_u32 &&
                       mailbox.store_u64(mailbox.userdata, 256, 0) &&
                       mailbox.store_u32(mailbox.userdata, 264, switch_choice.seed) &&
                       mailbox.store_u32(mailbox.userdata, 272, member.species) &&
                       mailbox.store_u32(mailbox.userdata, 4084, switch_choice.actor) &&
                       state.commands.Submit(mailbox, eevee::CommandKind::BattleSwitch, command_tick,
                                             static_cast<uint8_t>(switch_choice.slot + 1))) {
                switch_choice.tick = command_tick;
                state.toasts.Push(std::string("Switched to ") + member.name.data() + ".");
            }
        }
    }
    auto& choice = state.battle_choice;
    const bool direct_fresh = in_battle && choice.slot >= 0 && now < choice.expires;
    const auto direct_result = state.commands.Poll(mailbox, eevee::CommandKind::BattleDirectMove,
                                                    choice.direct_tick, direct_fresh, argument);
    const auto move_result = state.commands.Poll(mailbox, eevee::CommandKind::BattleMove,
                                                  skill_tick, skill_open, argument);
    const bool accepted = move_result == eevee::CommandResult::Accepted ||
                          direct_result == eevee::CommandResult::Accepted;
    if (direct_result == eevee::CommandResult::Expired && mailbox.store_u64)
        mailbox.store_u64(mailbox.userdata, 232, 0);
    if (accepted) {
        state.battle_choice = {};
        state.battle_skill_last_tick = {};
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, direct_result == eevee::CommandResult::Accepted
            ? "Eevee Fight: submitted move without opening the menu"
            : "Eevee Fight: submitted native move choice");
    }
    uint32_t completed_target{};
    const bool draft_finished = draft.token &&
        mailbox.load_u32(mailbox.userdata, 4080, &completed_target) && completed_target == draft.token;
    const bool draft_expired = draft.token && !draft_finished && !target_ready && in_battle &&
        (now >= draft.expires || direct_result == eevee::CommandResult::Expired);
    if (draft.token && (draft_finished || target_ready || !in_battle || draft_expired)) {
        if (mailbox.store_u32)
            mailbox.store_u32(mailbox.userdata, 4072, 0);
        draft = {};
    }
    // A move acknowledgment precedes the native target picker. Keep the move
    // page in place while the game decides whether to open it.
    if (!in_battle || !on_fight || draft.token || draft_finished) {
        state.battle_move_target_deadline = {};
        state.battle_move_target_seen = false;
        state.battle_last_moves = {};
    } else if (accepted) {
        state.battle_move_target_deadline = now + std::chrono::milliseconds(1500);
        state.battle_move_target_seen = false;
    }
    if (target_ready && on_fight)
        state.battle_move_target_seen = true;
    const bool target_closed = state.battle_move_target_seen && !target_ready &&
                               now - state.battle_target_sampled >= MessageFreshness;
    const bool move_without_target = !target_ready && !state.battle_move_target_seen &&
        state.battle_move_target_deadline != Clock::time_point{} && now >= state.battle_move_target_deadline;
    const bool target_accepted = target_result == eevee::CommandResult::Accepted;
    const bool move_finished = move_without_target || (target_closed && (command_ready || fresh_skill));
    if (move_finished || target_accepted) {
        state.battle_move_target_deadline = {};
        state.battle_move_target_seen = false;
    }
    const bool choosing_target = target_ready || state.battle_move_target_seen ||
                                state.battle_move_target_deadline != Clock::time_point{};
    state.battle_skill_open = skill_open && !accepted;
    int destination = 0;
    const bool on_catch_page = page == "wild_catch" || page == "wild_catch_bag" || page == "wild_catch_throw";
    if (in_catch && enter_aim && page == "wild_catch" && !state.catch_leave_pending)
        destination = 3;
    else if (encounter_visible && (!on_catch_page ||
             (!in_catch && page != "wild_catch") || (aim_page && state.catch_page_aimed && state.catch_ready)))
        destination = 2;
    else if (state.battle_forced_switch && !on_battle_party)
        destination = 13;
    else if (state.battle_forced_return && command_interactive) {
        state.battle_forced_return = false;
        destination = 1;
    }
    else if (draft_finished || (!draft.token && target_accepted))
        destination = 1;
    else if (in_battle && (!on_battle_page || (move_finished && on_fight && !fresh_skill) || switched))
        destination = 1;
    else if (!in_battle && !encounter_visible && (on_battle_page || on_catch_page))
        destination = state.field_return_page;
    constexpr auto item_command = eevee::CommandKind::BattleItem;
    const bool on_battle_bag = page == "battle_item";
    auto& bag = state.bag;
    if (state.commands.Pending(item_command)) {
        uint8_t target{};
        const auto result = state.commands.Poll(mailbox, item_command, command_tick,
            in_battle && now < state.battle_item_expires, target);
        if (result != eevee::CommandResult::Waiting) {
            mailbox.store_u64(mailbox.userdata, eevee::BattleItemQueueMailbox, 0);
            bag.Close();
            if (result == eevee::CommandResult::Accepted) {
                if (state.was_item_details)
                    state.return_from_item_details = true;
                destination = 1;
                host.log(host.userdata, EDEN_DSMOD_LOG_INFO, "Eevee Bag: submitted native battle item");
            } else {
                state.toasts.Push("The game could not use that item this turn.");
            }
        }
    } else if (in_battle && on_battle_bag && command_interactive && !state.commands.Pending() &&
               (bag.action == eevee::BagAction::UseImmediate || (bag.target >= 0 && bag.move_slot >= 0))) {
        const bool immediate = bag.action == eevee::BagAction::UseImmediate;
        const auto* member = immediate ? nullptr : &state.party[bag.target];
        const auto* item = eevee::BattleBagRow(bag, bag.source_row);
        const bool target_valid = immediate ? BagUseAvailable(state) :
            member->address == bag.target_address && member->record_seed == bag.target_seed &&
            BagTargetAvailable(state, bag.target) &&
            (bag.move_slot == eevee::BattleItemNoMove ||
             (member->moves[bag.move_slot] == bag.expected_move && BagMoveAvailable(state, *member, bag.move_slot)));
        if (!bag.ready || !item || item->packed != bag.source.packed || item->offset != bag.source.offset ||
            !target_valid || state.battle_item_actor != trainer_mode) {
            bag.Close();
            state.toasts.Push("The item or target changed. Try again.");
        } else if (mailbox.store_u32 && mailbox.store_u64 &&
                   mailbox.store_u32(mailbox.userdata, 360, item->offset) &&
                   mailbox.store_u32(mailbox.userdata, 364, item->packed) &&
                   mailbox.store_u32(mailbox.userdata, 376, member ? member->record_seed : 0) &&
                   mailbox.store_u32(mailbox.userdata, 4084, state.battle_item_actor) &&
                   mailbox.store_u32(mailbox.userdata, 272, member ? member->species : 0) &&
                   mailbox.store_u32(mailbox.userdata, eevee::ItemMoveMailbox,
                       (bag.expected_move << 8) | (immediate ? eevee::BattleItemNoMove : bag.move_slot)) &&
                   mailbox.store_u64(mailbox.userdata, 384, bag.inventory) &&
                   mailbox.store_u64(mailbox.userdata, 400, host.main_base + GameStateGot) &&
                   state.commands.Submit(mailbox, item_command, command_tick,
                       immediate ? eevee::BattleItemNoTarget : static_cast<uint8_t>(bag.target))) {
            state.battle_item_expires = now + std::chrono::seconds(3);
            state.toasts.Push(UsedItemMessage(eevee::NameAt(bag.names, item->id, "battle item")));
        } else {
            bag.Close();
            state.toasts.Push("The game could not use that item this turn.");
        }
    }
    host.publish_i64(host.userdata, "battle_tab_destination", destination);
    std::array<uint64_t, 4> moves{};
    uint32_t snapshot{}, count{};
    if (state.battle_skill_open && mailbox.load_u64) {
        count = move_count;
        for (unsigned slot = 0; slot < count; ++slot)
            mailbox.load_u64(mailbox.userdata, 48 + slot * 8, &moves[slot]);
    } else if (in_battle && on_fight && mailbox.load_u64 &&
               mailbox.load_u32(mailbox.userdata, 192, &snapshot) && !(snapshot & 1)) {
        if (snapshot != state.battle_move_snapshot) {
            state.battle_move_snapshot = snapshot;
            state.battle_move_last_snapshot = now;
        }
        if (state.battle_move_last_snapshot != Clock::time_point{} &&
            now - state.battle_move_last_snapshot < std::chrono::milliseconds(150) &&
            mailbox.load_u32(mailbox.userdata, 196, &count) && count <= moves.size()) {
            for (unsigned slot = 0; slot < count; ++slot)
                mailbox.load_u64(mailbox.userdata, 200 + slot * 8, &moves[slot]);
            uint32_t confirmed{};
            if (!mailbox.load_u32(mailbox.userdata, 192, &confirmed) || confirmed != snapshot)
                count = 0;
        } else {
            count = 0;
        }
    }
    if (on_fight) {
        if (choosing_target || draft.token) {
            moves = state.battle_last_moves;
            count = static_cast<uint32_t>(moves.size());
        } else if (count) {
            state.battle_last_moves = moves;
        }
    }
    const auto announce_move = [&](unsigned actor) {
        const auto active_slot = actor > 0 ? actor - 1 : state.battle_active_members.size();
        const auto identity = active && actor == trainer_mode ? active :
            active_slot < state.battle_active_members.size() ? state.battle_active_members[active_slot] : 0;
        const auto member = std::ranges::find_if(state.party, [identity](const Member& candidate) {
            return identity && MemberIdentity(candidate) == identity;
        });
        const auto* move_name = eevee::NameAt(state.detail_text.moves, choice.move, "a move");
        if (member != state.party.end())
            state.toasts.Push(std::string(member->name.data()) + " used " + move_name + ".");
        else
            state.toasts.Push(std::string("Used ") + move_name + ".");
    };
    bool choice_failed = false;
    if (choice.slot >= 0) {
        if (direct_result == eevee::CommandResult::Expired || move_result == eevee::CommandResult::Expired ||
            !in_battle || (!on_fight && !state.commands.Pending()) || now >= choice.expires) {
            choice = {};
            choice_failed = in_battle && on_fight;
        } else if (!state.commands.Pending()) {
            if (state.battle_skill_open) {
                const auto slot = static_cast<unsigned>(choice.slot);
                const uint64_t row = moves[slot];
                if (slot >= count || static_cast<uint32_t>(row) != choice.move ||
                    !((row >> 32) & 255) || !((eligible >> (8 * slot)) & 255) ||
                    !mailbox.store_u32 || !mailbox.store_u32(mailbox.userdata, 92, choice.move) ||
                    !state.commands.Submit(mailbox, eevee::CommandKind::BattleMove,
                                           skill_tick, static_cast<uint8_t>(slot + 1))) {
                    choice = {};
                    choice_failed = true;
                } else {
                    announce_move(trainer);
                }
            } else if (command_interactive && mailbox.store_u32 &&
                       (!draft.token || (trainer_mode == draft.actor + 1 &&
                           mailbox.store_u32(mailbox.userdata, 4080, 0) &&
                           mailbox.store_u32(mailbox.userdata, 4072, draft.token))) &&
                       mailbox.store_u32(mailbox.userdata, 92, choice.move) &&
                       state.commands.Submit(mailbox, eevee::CommandKind::BattleDirectMove,
                                             command_tick, static_cast<uint8_t>(choice.slot + 1))) {
                choice.direct_tick = command_tick;
                announce_move(trainer_mode);
            }
        }
    }
    if (choice_failed || draft_expired)
        state.toasts.Push("That move couldn't be chosen. Try again.");
    else if (in_battle && target_result == eevee::CommandResult::Expired)
        state.toasts.Push("That target couldn't be chosen. Try again.");
    if (on_fight && in_battle && !draft.token && !choosing_target && choice.slot < 0)
        host.publish_text(host.userdata, "battle_fight_prompt",
                          count ? "Choose a move" : "Waiting for live battle moves");
    state.battle_skill_usable = 0;
    for (unsigned slot = 0; slot < moves.size(); ++slot) {
        const uint64_t row = slot < count ? moves[slot] : 0;
        const unsigned move = static_cast<uint32_t>(row);
        const unsigned pp = (row >> 32) & 255, max_pp = (row >> 40) & 255;
        char key[48], value[24];
        const auto field = [&](const char* name) {
            std::snprintf(key, sizeof(key), "battle_fight_%s_%u", name, slot);
            return key;
        };
        const bool present = move && move <= 800 && pp <= max_pp && max_pp <= 64;
        const bool selectable = state.battle_skill_open ? ((eligible >> (8 * slot)) & 255) != 0
                                                        : command_ready;
        const bool draft_move = !draft.available ||
            DoubleMoveTargets(eevee::MoveData(state.detail_text.move_data, move), move, draft.actor) >= 0;
        const bool usable = present && selectable && pp && !accepted && !choosing_target &&
                            !draft.targets && !draft.token && draft_move &&
                            choice.slot < 0 && state.battle_switch.slot < 0 && !state.commands.Pending();
        state.battle_displayed_moves[slot] = present ? move : 0;
        host.publish_i64(host.userdata, field("present"), present);
        host.publish_i64(host.userdata, field("usable"), usable);
        char suffix[8];
        std::snprintf(suffix, sizeof(suffix), "_%u", slot);
        const unsigned displayed_move = state.battle_displayed_moves[slot];
        const auto entry = eevee::MoveData(state.detail_text.move_data, displayed_move);
        PublishMoveDetails(host, state.detail_text, displayed_move, entry, "battle_fight", suffix);
        const unsigned type = entry.empty() ? 18 : entry[0];
        for (unsigned icon = 0; icon < 18; ++icon) {
            char binding[24];
            std::snprintf(binding, sizeof(binding), "type_icon_%u", icon);
            host.publish_i64(host.userdata, field(binding), present && icon == type);
        }
        if (!present)
            continue;
        char card_source[64];
        std::snprintf(card_source, sizeof(card_source), "%s%u,%u", eevee::MoveCardPrefix.data(),
                      std::min(type, 18u), usable ? 1u : 0u);
        host.publish_text(host.userdata, field("card"), card_source);
        std::snprintf(value, sizeof(value), "Move #%u", move);
        host.publish_text(host.userdata, field("name"), eevee::NameAt(state.detail_text.moves, move, value));
        std::snprintf(value, sizeof(value), "%u / %u PP", pp, max_pp);
        host.publish_text(host.userdata, field("pp"), value);
        if (usable)
            state.battle_skill_usable |= 1u << slot;
    }
    return (in_battle && !command_interactive && !fresh_skill && !target_ready && !state.battle_forced_switch) || (encounter_visible && !state.catch_ready && !catch_aiming);
}

void SampleBattlePartyStatus(State& state) {
    if (!state.in_battle) {
        state.battle_party_status = {};
        state.battle_party_moves = {};
        return;
    }
    const auto& mailbox = state.battle_mailbox;
    uint32_t before{}, after{};
    if (!mailbox.load_u32 || !mailbox.load_u64 ||
        !mailbox.load_u32(mailbox.userdata, 280, &before) || !before || (before & 1))
        return;
    std::array<uint64_t, 6> snapshot{};
    decltype(state.battle_party_moves) moves{};
    for (unsigned i = 0; i < snapshot.size(); ++i) {
        if (!mailbox.load_u64(mailbox.userdata, 288 + 8 * i, &snapshot[i]))
            return;
        for (unsigned slot = 0; slot < moves[i].size(); ++slot)
            if (!mailbox.load_u32(mailbox.userdata, eevee::BattlePartyMovesMailbox + 16 * i + 4 * slot, &moves[i][slot]))
                return;
    }
    if (mailbox.load_u32(mailbox.userdata, 280, &after) && before == after) {
        state.battle_party_status = snapshot;
        state.battle_party_moves = moves;
    }
}

void Sample(void* instance, const EdenDsmodHostApi* host) {
    auto& state = *static_cast<State*>(instance);
    const auto now = Clock::now();
    const char* page = host->get_text ? host->get_text(host->userdata, "__page") : nullptr;
    const std::string_view raw_page = page ? page : "";
    const auto current_page = BagParentPage(raw_page);
    // Give page binds a zero sample before requesting the saved tab.
    // Keep the default Party page from overwriting the setting during startup.
    if (!raw_page.empty() && raw_page != FieldTabs.front())
        state.field_tab_restore_pending = false;
    host->publish_i64(host->userdata, "request_field_tab_restore",
                     state.field_tab_sampled && state.field_tab_restore_pending &&
                     raw_page == FieldTabs.front());
    state.field_tab_sampled = true;
    const auto field_tab = std::ranges::find(FieldTabs, raw_page);
    const auto save_tab = !state.field_tab_restore_pending && field_tab != FieldTabs.end()
        ? field_tab - FieldTabs.begin() + 1 : 0;
    host->publish_i64(host->userdata, "save_field_tab", save_tab);
    const bool item_details = raw_page != current_page;
    if (!item_details) {
        if (state.was_item_details && !state.return_from_item_details)
            state.bag.Close();
        state.return_from_item_details = false;
    }
    if (item_details && !state.was_item_details)
        state.details_item = state.bag.source;
    state.was_item_details = item_details;
    const bool bag_open = current_page == "bag";
    const bool battle_bag_open = current_page == "battle_item";
    const bool catch_bag_open = current_page == "wild_catch_bag";
    if (now >= state.next_read) {
        state.next_read = now + std::chrono::milliseconds(100);
        state.ready = ReadParty(state, *host);
        const auto player = ResolvePlayer(*host);
        const auto owner = player ? ReadPointer(*host, player + PlayerStorageOwnerOffset) : 0;
        const auto previous_environment = state.map.environment;
        eevee::SampleLiveMap(state.map, *host, player, owner);
        if (host->build_id[0] == 0x58 && !state.in_battle && !state.in_catch)
            state.ground_probe.Sample(*host, player, now);
        if (state.in_battle || state.in_catch) state.map.environment = previous_environment;
        if (bag_open || battle_bag_open || catch_bag_open)
            eevee::SampleLiveBag(state.bag, *host, owner);
        if (bag_open || battle_bag_open) {
            if (state.detail_text.move_data.empty() || state.detail_text.moves.empty() ||
                state.detail_text.personal.empty())
                eevee::LoadDetailsText(*host, state.detail_text);
        }
        if (state.ready && !state.logged) {
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: sampled live party");
            state.logged = true;
        }
    }
    const auto& mailbox = state.battle_mailbox;
    constexpr unsigned FadeTrace = 4096 + 128;
    uint32_t fade_sequence{};
    if (mailbox.mailbox_size >= 8192 && mailbox.load_u32 && mailbox.load_u64 &&
        mailbox.load_u32(mailbox.userdata, FadeTrace, &fade_sequence)) {
        if (fade_sequence - state.fade_trace_next > 64)
            state.fade_trace_next = fade_sequence - std::min(fade_sequence, 64u);
        while (state.fade_trace_next != fade_sequence) {
            const unsigned offset = FadeTrace + 32 + (state.fade_trace_next++ % 64) * 32;
            uint64_t caller{};
            uint32_t kind{}, channel{}, mode{}, frames{};
            if (!mailbox.load_u64(mailbox.userdata, offset, &caller) || caller < host->main_base + 4 ||
                !mailbox.load_u32(mailbox.userdata, offset + 8, &kind) ||
                !mailbox.load_u32(mailbox.userdata, offset + 12, &channel) ||
                !mailbox.load_u32(mailbox.userdata, offset + 16, &mode) ||
                !mailbox.load_u32(mailbox.userdata, offset + 20, &frames))
                continue;
            char log[144];
            const auto call = static_cast<unsigned long long>(caller - host->main_base - 4);
            constexpr const char* kinds[] = {"?", "transition", "color", "black", "clear"};
            const char* name = kinds[std::min<size_t>(kind, std::size(kinds) - 1)];
            if (kind == 1)
                std::snprintf(log, sizeof(log), "Eevee fade: %s at +0x%llx, channel %u, mode %u, frames %u",
                              name, call, channel, mode, frames);
            else
                std::snprintf(log, sizeof(log), "Eevee fade: %s at +0x%llx, channel %u", name, call, channel);
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, log);
        }
    }
    uint32_t message_token{};
    const bool message_attached = mailbox.load_u32 && mailbox.store_u32 &&
        mailbox.load_u32(mailbox.userdata, MessageTokenMailbox, &message_token);
    if (message_token != state.message_token) {
        state.message_token = message_token;
        state.message_sampled = now;
    }
    const bool message_waiting = message_attached && message_token &&
                                 now - state.message_sampled < MessageFreshness;
    bool message_modal = false;
    for (size_t index = 0; message_attached && index < MessageVisibleMailboxes.size(); ++index) {
        uint32_t tick{};
        if (!mailbox.load_u32(mailbox.userdata, MessageVisibleMailboxes[index], &tick))
            continue;
        if (tick != state.message_visible_ticks[index]) {
            state.message_visible_ticks[index] = tick;
            state.message_visible_sampled[index] = now;
        }
        message_modal |= now - state.message_visible_sampled[index] < MessageFreshness;
    }
    uint32_t field_scene_tick{};
    const bool field_scene_attached = mailbox.load_u32 &&
        mailbox.load_u32(mailbox.userdata, FieldSceneTickMailbox, &field_scene_tick);
    if (field_scene_attached && field_scene_tick != state.field_scene_tick) {
        state.field_scene_tick = field_scene_tick;
        state.field_scene_sampled = now;
    }
    const bool field_scene_active = field_scene_attached &&
        now - state.field_scene_sampled < MessageFreshness;
    host->publish_i64(host->userdata, "message_waiting", message_waiting);
    uint32_t party_tick{};
    const bool party_attached = mailbox.load_u32 && mailbox.load_u32(mailbox.userdata, 160, &party_tick);
    if (party_attached && party_tick != state.party_menu_tick) {
        state.party_menu_tick = party_tick;
        state.party_menu_last_tick = now;
    }
    const bool party_menu = party_attached && state.party_menu_last_tick != Clock::time_point{} &&
                            now - state.party_menu_last_tick < std::chrono::milliseconds(150);
    uint32_t party_input{};
    const bool party_available = party_menu && mailbox.load_u32(mailbox.userdata, 164, &party_input) &&
                                 party_input;
    const auto finish_party_swap = [&](bool applied) {
        state.toasts.Push(applied ? "Swapped Pok\u00e9mon." : "The party swap failed. Try again.");
        state.party_swap_source = -1;
        state.party_swap_target = -1;
        state.selected = 0;
        state.party_swap_observe_until = {};
    };
    if (state.follower_request >= 0) {
        const bool returning = state.follower_expected == state.follower_request;
        if (ChangeLiveFollower(state, *host)) {
            const auto& member = state.party[state.follower_request];
            const char* possessive = member.gender == 0 ? "his" : member.gender == 1 ? "her" : "their";
            state.toasts.Push(std::string(member.name.data()) +
                              (returning ? " returned to " : " came out of ") +
                              possessive + " ball.");
        } else {
            state.toasts.Push("Could not change the follower. Try another party member.");
        }
        state.follower_request = -1;
    }
    if (state.party_swap_target >= 0) {
        uint8_t argument{};
        const bool submitted = state.commands.Pending(eevee::CommandKind::SwapParty);
        if (submitted) {
            const auto result = state.commands.Poll(mailbox, eevee::CommandKind::SwapParty,
                                                    party_tick, party_available, argument);
            if (result == eevee::CommandResult::Accepted) {
                state.next_read = now;
                state.party_swap_observe_until = now + std::chrono::seconds(1);
                host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: native swap callback ran");
            } else if (result == eevee::CommandResult::Expired) {
                finish_party_swap(false);
            }
        } else if (state.party_swap_observe_until != Clock::time_point{}) {
            const auto& source = state.party[state.party_swap_source];
            const auto& target = state.party[state.party_swap_target];
            if (state.ready && source.address == state.party_swap_target_address &&
                source.record_seed == state.party_swap_target_seed &&
                target.address == state.selected && target.record_seed == state.party_swap_seed) {
                host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: observed native party order");
                finish_party_swap(true);
            } else if (now >= state.party_swap_observe_until) {
                finish_party_swap(false);
            }
        } else if (party_menu) {
            const auto from = static_cast<unsigned>(state.party_swap_source);
            const auto to = static_cast<unsigned>(state.party_swap_target);
            const bool same_party = state.ready && from < state.party.size() && to < state.party.size() &&
                state.party[from].address == state.selected && state.party[from].record_seed == state.party_swap_seed &&
                state.party[to].address == state.party_swap_target_address &&
                state.party[to].record_seed == state.party_swap_target_seed;
            if (!party_available || !same_party || state.commands.Pending() || !mailbox.store_u64 ||
                !mailbox.store_u64(mailbox.userdata, 144, state.selected) ||
                !mailbox.store_u64(mailbox.userdata, 152, state.party_swap_target_address) ||
                !state.commands.Submit(mailbox, eevee::CommandKind::SwapParty, party_tick,
                                       static_cast<uint8_t>(from | (to << 3))))
                finish_party_swap(false);
        } else {
            const bool applied = SwapLiveParty(state, *host);
            if (applied) {
                state.ready = ReadParty(state, *host);
                state.next_read = now;
                host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: swapped two live party slots");
            }
            finish_party_swap(applied);
        }
    }
    uint32_t summary_tick{};
    const bool summary_attached = mailbox.load_u32 &&
                                  mailbox.load_u32(mailbox.userdata, 168, &summary_tick);
    if (summary_attached && summary_tick != state.summary_tick) {
        state.summary_tick = summary_tick;
        state.summary_last_tick = now;
    }
    const bool summary_open = summary_attached && state.summary_last_tick != Clock::time_point{} &&
                              now - state.summary_last_tick < std::chrono::milliseconds(150);
    uint32_t summary_input{};
    const bool summary_available = summary_open &&
        mailbox.load_u32(mailbox.userdata, 172, &summary_input) && summary_input;
    auto& swap = state.swap;
    if (swap.destination >= 0) {
        const auto* member = state.popup == Popup::Details ? SelectedMember(state) : nullptr;
        const auto finish = [&](bool applied) {
            if (applied)
                state.detail_move = swap.destination;
            state.toasts.Push(applied ? "Swapped moves." : "The move swap failed. Try again.");
            swap = {};
        };
        if (state.commands.Pending(eevee::CommandKind::SwapMoves)) {
            uint8_t argument{};
            const auto result = state.commands.Poll(mailbox, eevee::CommandKind::SwapMoves,
                                                    summary_tick, summary_available, argument);
            if (result == eevee::CommandResult::Accepted) {
                state.next_read = now;
                swap.observe_until = now + std::chrono::seconds(1);
                host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Moves: native swap callback ran");
            } else if (result == eevee::CommandResult::Expired) {
                finish(false);
            }
        } else if (swap.observe_until != Clock::time_point{}) {
            auto expected = swap.moves;
            std::swap(expected[swap.source], expected[swap.destination]);
            if (state.ready && member && member->record_seed == swap.seed && member->moves == expected) {
                host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Moves: observed native move order");
                finish(true);
            } else if (now >= swap.observe_until) {
                finish(false);
            }
        } else if (summary_open) {
            const auto from = static_cast<unsigned>(swap.source);
            const auto to = static_cast<unsigned>(swap.destination);
            const bool same_moves = state.ready && member && member->record_seed == swap.seed &&
                member->moves == swap.moves && from < 4 && to < 4 && from != to &&
                swap.moves[from] && swap.moves[to];
            if (!summary_available || !same_moves || state.commands.Pending() ||
                !mailbox.store_u64 || !mailbox.store_u32 ||
                !mailbox.store_u64(mailbox.userdata, 176, member->address) ||
                !mailbox.store_u32(mailbox.userdata, 184, swap.moves[from] | (swap.moves[to] << 16)) ||
                !state.commands.Submit(mailbox, eevee::CommandKind::SwapMoves, summary_tick,
                                       static_cast<uint8_t>(from | (to << 2))))
                finish(false);
        } else {
            const bool applied = member && SwapLiveMoves(state, *host, *member);
            if (applied) {
                state.ready = ReadParty(state, *host);
                state.next_read = now;
                host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee Party: swapped two live move slots");
            }
            finish(applied);
        }
    }
    // A native menu can tick alongside the field. Route the request to the
    // active view so it can refresh its own display in the same game update.
    uint32_t field_tick{};
    const bool field_attached = mailbox.load_u32 &&
        mailbox.load_u32(mailbox.userdata, 352, &field_tick);
    if (field_attached && field_tick != state.bag_field_tick) {
        state.bag_field_tick = field_tick;
        state.bag_field_last_tick = now;
    }
    const bool field_open = field_attached && state.bag_field_last_tick != Clock::time_point{} &&
        now - state.bag_field_last_tick < std::chrono::milliseconds(150);
    const bool observe_escape = bag_open && state.bag.ready &&
        std::ranges::any_of(state.bag.pockets[eevee::GeneralBagPocket], [](const auto& item) {
            return eevee::FieldUseFor(item.id) == eevee::BagFieldUse::EscapeRope;
        });
    if (mailbox.store_u32)
        mailbox.store_u32(mailbox.userdata, eevee::SampleEscapeRopeMailbox, observe_escape);
    uint32_t escape_allowed{};
    state.escape_rope_allowed = observe_escape && field_open &&
        mailbox.load_u32(mailbox.userdata, eevee::EscapeRopeAllowedMailbox, &escape_allowed) && escape_allowed;
    uint32_t evolution_tick{};
    const bool evolution_attached = mailbox.mailbox_size >= 8192 && mailbox.load_u32 &&
        mailbox.load_u32(mailbox.userdata, eevee::EvolutionItemTickMailbox, &evolution_tick);
    if (evolution_attached && evolution_tick != state.evolution_item_tick) {
        state.evolution_item_tick = evolution_tick;
        state.evolution_item_last_tick = now;
    }
    const bool evolution_ready = evolution_attached && evolution_tick &&
        now - state.evolution_item_last_tick < std::chrono::milliseconds(150) &&
        !party_menu && !summary_open && !message_modal && !field_scene_active;
    constexpr unsigned Field = 1, Party = 2, Summary = 3, EvolutionItem = eevee::EvolutionItemRoute;
    const auto use_item = eevee::CommandKind::UseItem;
    auto& bag = state.bag;
    constexpr uint8_t NoPartyTarget = 0xff;
    const bool field_item = bag.action == eevee::BagAction::UseImmediate;
    if (state.evolution_item_active) {
        uint32_t phase{}, incoming{}, choice{}, outer{}, inner{}, status{};
        mailbox.load_u32(mailbox.userdata, 4096 + 80, &outer);
        mailbox.load_u32(mailbox.userdata, 4096 + 84, &inner);
        mailbox.load_u32(mailbox.userdata, 4096 + 28, &status);
        const auto trace = outer | (inner << 8) | (status << 16);
        if (trace != state.evolution_trace) {
            state.evolution_trace = trace;
            char details[128];
            std::snprintf(details, sizeof(details), "Eevee evolution: native phases %u/%u, status %u",
                          outer, inner, status);
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, details);
        }
        if (mailbox.load_u32(mailbox.userdata, eevee::EvolutionItemStateMailbox, &phase)) {
            state.evolution_move = 0;
            if (phase == 1 &&
                mailbox.load_u32(mailbox.userdata, eevee::EvolutionItemMoveMailbox, &incoming) &&
                mailbox.load_u32(mailbox.userdata, eevee::EvolutionItemChoiceMailbox, &choice) && !choice) {
                if (bag_open && bag.target >= 0)
                    state.evolution_move = incoming;
                else
                    mailbox.store_u32(mailbox.userdata, eevee::EvolutionItemChoiceMailbox, eevee::SkipLevelMove);
            }
            if (phase == 0) {
                uint32_t outcome{};
                mailbox.load_u32(mailbox.userdata, eevee::EvolutionItemResultMailbox, &outcome);
                const bool candy = bag.source.id == eevee::RareCandyId;
                bag.Close();
                state.evolution_item_active = false;
                state.ready = ReadParty(state, *host);
                constexpr const char* results[] = {
                    "The game could not use the item.",
                    "The Pok\xC3\xA9mon gained a level.",
                    "Evolution is complete.",
                    "Evolution was canceled.",
                    "Evolution completed, but the stone could not be spent.",
                };
                const auto* notice = outcome == 3 && candy ? "The Pok\xC3\xA9mon gained a level. Evolution was canceled." :
                    results[std::min<size_t>(outcome, std::size(results) - 1)];
                host->log(host->userdata, outcome == 0 || outcome == 4 ? EDEN_DSMOD_LOG_WARNING :
                    EDEN_DSMOD_LOG_INFO, notice);
                if (candy && outcome >= 1 && outcome <= 3) {
                    state.toasts.Push("Rare Candy was used.");
                    CaptureCandyResult(state);
                } else {
                    state.toasts.Push(notice);
                }
            }
        }
    } else if (state.commands.Pending(use_item)) {
        const auto route = state.bag_consumer;
        const auto tick = route == EvolutionItem ? evolution_tick :
            route == Summary ? summary_tick : route == Party ? party_tick : field_tick;
        const bool fresh = route == EvolutionItem ? evolution_ready :
            route == Summary ? summary_open : route == Party ? party_menu : field_open;
        uint8_t argument{};
        const auto result = state.commands.Poll(mailbox, use_item, tick, fresh, argument);
        if (result != eevee::CommandResult::Waiting) {
            const bool applied = result == eevee::CommandResult::Accepted;
            uint32_t phase{};
            mailbox.load_u32(mailbox.userdata, 396, &phase);
            constexpr const char* failures[] = {
                "Eevee Bag: item request did not reach the selected view",
                "Eevee Bag: item request lost its field session",
                "Eevee Bag: item inventory changed before use",
                "Eevee Bag: item target changed before use",
                "Eevee Bag: native eligibility rejected the item",
                "Eevee Bag: native item handler declined the request",
                "Eevee Bag: native inventory did not consume the item",
                "Eevee Bag: an effect of this type is already active",
                "Eevee Bag: native Escape Rope eligibility rejected this location",
                "Eevee Bag: Exp. Share was turned off",
                "Eevee Bag: the native map transfer could not start",
            };
            host->log(host->userdata, applied ? EDEN_DSMOD_LOG_INFO : EDEN_DSMOD_LOG_WARNING,
                applied ? (route == EvolutionItem ? "Eevee Bag: started field evolution item sequence" :
                           argument == NoPartyTarget ? "Eevee Bag: applied native field item" :
                                              "Eevee Bag: applied and consumed native party item") :
                failures[std::min<size_t>(phase, std::size(failures) - 1)]);
            if (route == EvolutionItem) {
                state.evolution_item_active = applied;
                state.evolution_trace = 0;
                if (!applied) {
                    bag.Close();
                    state.toasts.Push("The game could not use that item here.");
                }
            } else if (bag.target >= 0 || field_item) {
                const auto field_use = eevee::FieldUseFor(bag.source.id);
                uint32_t spent{};
                if (applied && !field_item)
                    mailbox.load_u32(mailbox.userdata, eevee::ItemSpentMailbox, &spent);
                const bool learned = applied && BagTmMove(bag);
                const bool fed_candy = applied && spent && bag.selected == eevee::CandyBagPocket;
                if (applied && !field_item && !learned)
                    state.toasts.Push(UsedItemMessage(eevee::NameAt(bag.names, bag.source.id, "item")));
                const bool specific_failure = field_item && (phase == 7 || phase == 8 || phase == 10);
                FinishBagAction(state, *host, applied, spent, !specific_failure);
                if (fed_candy)
                    CaptureCandyResult(state);
                if (learned)
                    state.toasts.Push("The Pok\xC3\xA9mon learned the move.");
                if (field_item) {
                    if (applied) {
                        switch (field_use) {
                        case eevee::BagFieldUse::Repel: state.toasts.Push("Repel is now active."); break;
                        case eevee::BagFieldUse::Lure: state.toasts.Push("Lure is now active."); break;
                        case eevee::BagFieldUse::EscapeRope: state.toasts.Push("Used an Escape Rope."); break;
                        case eevee::BagFieldUse::ExpShare:
                            state.toasts.Push(phase == 9 ? "Exp. Share turned off." : "Exp. Share turned on.");
                            break;
                        case eevee::BagFieldUse::None: break;
                        }
                    } else if (phase == 7) {
                        state.toasts.Push("This type of effect is already active.");
                    } else if (phase == 8) {
                        state.toasts.Push("You can't use an Escape Rope here.");
                    } else if (phase == 10) {
                        state.toasts.Push("The escape failed. You kept your Escape Rope.");
                    }
                }
            }
        }
    } else if (bag_open && ((bag.target >= 0 && bag.move_slot >= 0) || field_item) &&
               !state.in_battle && !state.in_catch) {
        const bool evolution_item = bag.source.id == eevee::RareCandyId || eevee::IsEvolutionStone(bag.source.id);
        const auto route = evolution_item ? EvolutionItem :
            field_item ? Field : summary_open ? Summary : party_menu ? Party : Field;
        const auto tick = route == EvolutionItem ? evolution_tick :
            route == Summary ? summary_tick : route == Party ? party_tick : field_tick;
        uint32_t summary_item_ready{};
        const bool ready = route == EvolutionItem ? evolution_ready : route == Summary ?
            mailbox.load_u32(mailbox.userdata, 392, &summary_item_ready) && summary_item_ready :
            route == Party ? party_available : field_open && (!field_item || (!party_menu && !summary_open));
        const auto* item = bag.ready ? bag.Find(bag.source.id) : nullptr;
        if (!ready && route != EvolutionItem) {
            const bool updated_game = host->build_id[0] == 0x58;
            const std::array<uint64_t, 3> offsets = updated_game ?
                std::array<uint64_t, 3>{0x2F8A80, 0x86EA44, 0x127104} :
                std::array<uint64_t, 3>{0x2F8BB0, 0x86EB74, 0x127104};
            std::array<uint32_t, 3> hooks{};
            for (size_t i = 0; i < offsets.size(); ++i)
                host->read_memory(host->userdata, host->main_base + offsets[i], &hooks[i], sizeof(hooks[i]));
            char message[160]{};
            std::snprintf(message, sizeof(message),
                "Eevee Bag: native route %u unavailable; ticks %u/%u/%u; hooks %08x/%08x/%08x",
                route, field_tick, party_tick, summary_tick, hooks[0], hooks[1], hooks[2]);
            host->log(host->userdata, EDEN_DSMOD_LOG_WARNING, message);
        }
        if (!ready || state.commands.Pending() || !item || item->packed != bag.source.packed ||
            item->offset != bag.source.offset ||
            (field_item ? !BagUseAvailable(state) : !BagTargetAvailable(state, bag.target)) ||
            !mailbox.store_u32 || !mailbox.store_u64 ||
            (route != EvolutionItem && bag.selected == eevee::CandyBagPocket && !SendCandyTable(state)) ||
            !mailbox.store_u32(mailbox.userdata, eevee::ItemMoveMailbox,
                field_item ? 0 : (bag.expected_move << 8) | static_cast<unsigned>(bag.move_slot)) ||
            !mailbox.store_u32(mailbox.userdata, 396, 0) ||
            !mailbox.store_u32(mailbox.userdata, 356, route) ||
            !mailbox.store_u32(mailbox.userdata, 360, item->offset) ||
            !mailbox.store_u32(mailbox.userdata, 364, item->packed) ||
            !mailbox.store_u64(mailbox.userdata, 368, bag.target_address) ||
            !mailbox.store_u32(mailbox.userdata, 376, bag.target_seed) ||
            !mailbox.store_u64(mailbox.userdata, 384, bag.inventory) ||
            !mailbox.store_u64(mailbox.userdata, 400, host->main_base + GameStateGot) ||
            !state.commands.Submit(mailbox, use_item, tick,
                                   field_item ? NoPartyTarget : static_cast<uint8_t>(bag.target))) {
            FinishBagAction(state, *host, false, 1, ready);
            if (!ready)
                state.toasts.Push(route == EvolutionItem || field_item ? "Return to the field to use this item." :
                                  "The game is not ready to use this item. Try again.");
        } else {
            state.bag_consumer = route;
            if (bag.target >= 0 && bag.selected == eevee::CandyBagPocket) {
                state.candy_before = state.party[bag.target];
                state.candy_result_item = bag.source.id;
            }
        }
    }
    const bool battle_scene_active = PublishBattleControls(state, *host, now);
    host->publish_i64(host->userdata, "scene_tap_block",
                      !message_waiting && (message_modal || field_scene_active || battle_scene_active));
    SampleBattlePartyStatus(state);
    UpdateBattlePartyOrder(state);
    PublishBattle(state, *host);
    state.environment.Update(state.map.environment, now);
    const auto scene_key = state.scene_animation.Update(*host, state.ground_probe.selected_background,
                                                        state.environment.current, now);
    const auto environment_key = scene_key.empty() ? state.environment.Key() : scene_key;
    host->publish_text(host->userdata, "eevee.environment", environment_key.c_str());
    eevee::PublishLiveMap(state.map, *host, now);
    eevee::PublishMapInfo(state.map, *host);
    if (item_details && bag_open && bag.ready && !state.commands.Pending() && !state.evolution_item_active &&
        state.details_item.id && bag.action == eevee::BagAction::Closed) {
        const auto* remaining = bag.Find(state.details_item.id);
        if (remaining) {
            bag.source = *remaining;
            state.details_item = *remaining;
        } else {
            state.return_from_item_details = true;
        }
    }
    host->publish_i64(host->userdata, "bag_item_detail_return", item_details && state.return_from_item_details ?
                      (battle_bag_open ? 2 : catch_bag_open ? 3 : 1) : 0);
    if (item_details) {
        PublishItemDetails(state, *host, battle_bag_open ? eevee::BagView::Battle :
                                       catch_bag_open ? eevee::BagView::Catch : eevee::BagView::Field);
    }
    if (bag_open && !state.in_battle) {
        const bool processing_item = state.commands.Pending(use_item) || state.evolution_item_active;
        if (!processing_item && bag.source.id) {
            const auto* source = bag.Find(bag.source.id);
            if (!bag.ready || !source || source->packed != bag.source.packed ||
                source->offset != bag.source.offset)
                bag.Close();
        }
        if (!processing_item && bag.action == eevee::BagAction::Use && !BagUseAvailable(state))
            bag.Close();
        if (bag.destination.id) {
            const bool swapped = SwapBagItems(state, *host);
            FinishBagAction(state, *host, swapped);
            if (swapped)
                state.toasts.Push("Swapped items.");
        }
        eevee::PublishLiveBag(bag, *host, eevee::BagView::Field, state.detail_text.move_data, [&](const auto& item) { return !BagUseAvailable(state, item); });
        PublishBagActions(state, *host);
    } else if (battle_bag_open && state.in_battle) {
        eevee::PublishLiveBag(bag, *host, eevee::BagView::Battle, state.detail_text.move_data, [&](const auto& item) { return !BagUseAvailable(state, item); });
        PublishBagActions(state, *host);
    } else if (catch_bag_open && state.in_catch) {
        eevee::PublishLiveBag(bag, *host, eevee::BagView::Catch, state.detail_text.move_data, [&](const auto& item) {
            return !CatchBagActionAvailable(state, item);
        });
        const auto* item = eevee::CatchBagRow(bag, bag.source_row);
        const bool menu = item && item->id == bag.source.id && bag.action == eevee::BagAction::Menu;
        const bool actionable = menu && CatchBagActionAvailable(state, *item);
        const bool ball = actionable && eevee::IsCatchBall(item->id);
        const bool berry = actionable && eevee::IsCatchBerry(item->id);
        for (const auto* key : {"bag_menu_catch_details_open", "bag_menu_catch_details_anchor_0"})
            host->publish_i64(host->userdata, key, menu && !actionable);
        for (const auto* key : {"bag_menu_catch_switch_open", "bag_menu_catch_switch_anchor_0"})
            host->publish_i64(host->userdata, key, ball);
        for (const auto* key : {"bag_menu_catch_use_open", "bag_menu_catch_use_anchor_0"})
            host->publish_i64(host->userdata, key, berry);
        if (menu) {
            const auto scroll = host->get_i64 ? host->get_i64(host->userdata, "@scroll:bag_items", 0) : 0;
            host->publish_i64(host->userdata, "bag_menu_y", std::clamp<int64_t>(124 + static_cast<int64_t>(bag.source_row) * 94 - scroll -
                                              (actionable ? 102 : 53), 65, actionable ? 696 : 794));
        }
    } else if (!state.evolution_item_active) {
        state.bag.Close();
    }
    host->publish_i64(host->userdata, "party_details_open", 0);
    host->publish_i64(host->userdata, "battle_pokemon_details_open", 0);
    host->publish_i64(host->userdata, "party_detail_tab", state.in_battle ? 0 : state.details_tab);
    host->publish_i64(host->userdata, "battle_pokemon_detail_tab", state.in_battle ? state.details_tab : 0);
    state.details_tab = 0;
    state.toasts.Publish(*host, now);
    if (!state.ready)
        return;
    host->publish_i64(host->userdata, "party_ready", 1);
    const auto player = ResolvePlayer(*host);
    const auto live_party = player ? ReadPointer(*host, player + PlayerPartyOffset) : 0;
    state.follower_known = live_party && !state.in_battle &&
        host->read_memory(host->userdata, live_party + PartyFollowerOffset,
                          &state.follower, sizeof(state.follower)) && state.follower <= NoFollower;
    if (state.follower_known && state.follower < state.party.size() &&
        state.party[state.follower].address) {
        char key[32];
        std::snprintf(key, sizeof(key), "party_follower_%u", static_cast<unsigned>(state.follower));
        host->publish_i64(host->userdata, key, 1);
    }
    PublishPopup(state, *host);
    for (unsigned slot = 0; slot < state.party.size(); ++slot)
        PublishPartyCard(state, *host, state.party[state.battle_party_order[slot]], "party", slot);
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
        if (source == eevee::FightIconKey)
            return host && eevee::LoadFightIcon(*host, receiver, sink);
        if (source == "module:eevee-details:font") {
            auto& state = *static_cast<State*>(instance);
            std::lock_guard lock(state.font_mutex);
            if (state.font.rgba.empty())
                return false;
            sink(receiver, 1024, 1024, state.font.rgba.data(), state.font.rgba.size());
            host->log(host->userdata, EDEN_DSMOD_LOG_INFO, "Eevee: loaded game font atlas");
            return true;
        }
        if (source.starts_with(eevee::SceneImagePrefix)) {
            if (!instance || !host) return false;
            const auto image = static_cast<State*>(instance)->scene_animation.Render(
                *host, source.substr(eevee::SceneImagePrefix.size()));
            if (image.Empty()) return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::EnvironmentPrefix)) {
            const auto image = eevee::EnvironmentImage(source.substr(eevee::EnvironmentPrefix.size()));
            if (image.Empty()) return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::PageBackgroundPrefix)) {
            const auto image = eevee::PageBackground(source.substr(eevee::PageBackgroundPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-toast:panel") {
            constexpr int width = 1176, height = 76, border = 2;
            constexpr uint8_t outline = 124;
            auto image = eevee::RoundedDetailsMask(width, height, 20.0f);
            const auto fill = eevee::RoundedDetailsMask(width - 2 * border, height - 2 * border,
                                                        20.0f - border);
            for (int y = 0; y < height; ++y) {
                const int shade = y < height / 2 ? 255 : 233;
                for (int x = 0; x < width; ++x) {
                    auto* pixel = image.At(x, y);
                    const int coverage = x >= border && x < width - border &&
                                         y >= border && y < height - border
                                             ? fill.At(x - border, y - border)[3] : 0;
                    const auto value = static_cast<uint8_t>(outline + (shade - outline) * coverage / 255);
                    pixel[0] = pixel[1] = pixel[2] = value;
                }
            }
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::InfoBoxPrefix)) {
            const auto image = eevee::InfoBoxImage(source.substr(eevee::InfoBoxPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-map:outline" || source == "module:eevee-map:mask") {
            const bool outline = source.ends_with(":outline");
            auto image = outline ? eevee::RoundedDetailsMask(1220, 932, 24.0f)
                                 : eevee::RoundedDetailsMask(1214, 926, 21.0f);
            if (outline) {
                const auto color = eevee::ResolvePageTheme("map")->border;
                for (size_t i = 0; i < image.rgba.size(); i += 4) {
                    image.rgba[i] = static_cast<uint8_t>(color >> 16);
                    image.rgba[i + 1] = static_cast<uint8_t>(color >> 8);
                    image.rgba[i + 2] = static_cast<uint8_t>(color);
                }
            }
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-party:card" || source == "module:eevee-party:empty" ||
            source == "module:eevee-party:card-vertical" || source == "module:eevee-party:empty-vertical" ||
            source == "module:eevee-party:card-fainted" || source == "module:eevee-party:card-fainted-vertical") {
            const bool vertical = source.ends_with("-vertical");
            const bool filled = source.starts_with("module:eevee-party:card");
            const int width = vertical ? 184 : 530, height = vertical ? 274 : 232;
            const float radius = vertical ? 18.0f : 32.0f;
            const auto image = filled ? eevee::PartyCard(width, height, radius, source.find("-fainted") != std::string_view::npos)
                                      : eevee::RoundedDetailsMask(width, height, radius);
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::PartyHpPrefix)) {
            const auto image = eevee::PartyHpTrack(source.substr(eevee::PartyHpPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source.starts_with(eevee::PopupMenuPrefix)) {
            const auto image = eevee::PopupMenuSurface(source.substr(eevee::PopupMenuPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == "module:eevee-party:follower-star") {
            const auto image = eevee::PartyFollowerStar();
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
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
        if (source.starts_with(eevee::MoveCardPrefix)) {
            const auto image = eevee::FightMoveCard(source.substr(eevee::MoveCardPrefix.size()));
            if (image.Empty())
                return false;
            sink(receiver, image.w, image.h, image.rgba.data(), image.rgba.size());
            return true;
        }
        if (source == eevee::BagPocketImage || source.starts_with(eevee::BagWellPrefix)) {
            const auto image = source == eevee::BagPocketImage
                                   ? eevee::RenderMoveCard(0, 433, 91, 91, true, false, false)
                                   : eevee::BagPocketWell(source.substr(eevee::BagWellPrefix.size()));
            if (image.Empty())
                return false;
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
        if (source.starts_with(eevee::StatsPrefix)) {
            const auto image = eevee::RenderStats(source.substr(eevee::StatsPrefix.size()));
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
    [](void* instance, const EdenDsmodHostExtensions* host) {
        if (host && host->mailbox_size >= 4096)
            static_cast<State*>(instance)->battle_mailbox = *host;
    }, PartyAction, LoadImage,
};

const EdenDsmodModuleWriteExtensions Writes{
    EDEN_DSMOD_WRITE_EXT_VERSION, sizeof(EdenDsmodModuleWriteExtensions), EDEN_DSMOD_WRITE_EXT_HASH,
    [](void* instance, const EdenDsmodHostWriteApi* host) {
        if (host && host->struct_size >= sizeof(*host))
            static_cast<State*>(instance)->writer = *host;
    },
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


extern "C" __attribute__((visibility("default"))) const EdenDsmodModuleWriteExtensions*
eden_dsmod_get_write_extensions(uint32_t version, uint64_t hash) {
    return version == Writes.version && hash == Writes.abi_hash ? &Writes : nullptr;
}
