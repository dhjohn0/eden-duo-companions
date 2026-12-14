// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_details.h"

namespace eevee {
struct BagPocket {
    size_t offset;
    size_t capacity;
};

// Offsets within MyItem's packed inventory. Keep the display order in eevee_widgets.py.
inline constexpr size_t MedicineBagPocket = 0;
inline constexpr size_t CatchBagPocket = 4;
inline constexpr size_t BattleBagPocket = 5;
enum class BagView { Field, Battle, Catch };

inline constexpr unsigned CatchSelectedBallMailbox = 3868;

inline bool IsCatchBall(unsigned id) {
    return (id >= 1 && id <= 5) || id == 12;
}

inline bool IsCatchBerry(unsigned id) {
    return id == 164 || id == 166 || id == 168 || (id >= 861 && id <= 866);
}
inline constexpr size_t GeneralBagPocket = 6;

inline constexpr bool IsBattleBagPocket(size_t pocket) {
    return pocket == MedicineBagPocket || pocket == BattleBagPocket;
}
inline constexpr std::array<BagPocket, GeneralBagPocket + 1> BagPockets{{
    {0x000, 60}, {0x0f0, 108}, {0x5c0, 150}, {0x2a0, 200}, {0x818, 50}, {0x8e0, 150}, {0xb38, 150},
}};

inline constexpr bool IsGeneralBagItem(unsigned id) {
    // The six pocket launchers, Pokémon Box, and Town Map already have companion shortcuts.
    constexpr std::array excluded{121u, 122u, 123u, 124u, 125u, 127u, 128u, 442u};
    return std::ranges::find(excluded, id) == excluded.end();
}

inline constexpr uint64_t BagOwnerOffset = 0x68;
inline constexpr uint64_t BagInventoryOffset = 0x54;
inline constexpr uint64_t BagFirstPocketOffset = 0xde8;

struct BagItem {
    unsigned id{}, count{};
    size_t offset{};
    uint32_t packed{};
};

struct PartyItemEffect {
    unsigned cures{}, heal{};
    bool revive{}, restore_all_pp{};

    bool CuresStatus(unsigned status) const {
        // The party record stores a single persistent condition, not a bitmask.
        constexpr std::array status_bits{0u, 16u, 1u, 8u, 4u, 2u};
        return status < status_bits.size() && (cures & status_bits[status]);
    }

    bool CanUse(unsigned hp, unsigned max_hp, unsigned status) const {
        return max_hp && hp <= max_hp &&
               (revive ? hp == 0 : hp && ((heal && hp < max_hp) || CuresStatus(status)));
    }

    unsigned RestoredHp(unsigned hp, unsigned max_hp) const {
        if (heal == 255)
            return max_hp;
        if (heal == 254)
            return std::max(1u, max_hp / 2);
        return std::min(max_hp, hp + heal);
    }
};

inline PartyItemEffect ReadPartyItemEffect(std::span<const uint8_t> data) {
    if (data.size() != 36 || data[10] != 1 || data[12] != 1)
        return {};
    // Single-Pokémon recovery. The PP-all flag does not need a move slot.
    const auto flags = ReadLittleEndian<uint32_t>(data, 16);
    const auto secondary = ReadLittleEndian<uint16_t>(data, 20);
    if ((flags & ~0x13fu) || (secondary & ~0x600u) || data[22])
        return {};
    const bool revive = (flags & 0x100) != 0;
    return {flags & 0x1f, revive || (secondary & 0x400) ? data[29] : 0u, revive, bool(secondary & 0x200u)};
}

inline constexpr unsigned RareCandyId = 50;
inline constexpr unsigned EvolutionItemTickMailbox = 3912;
inline constexpr unsigned EvolutionItemRoute = 4;
inline constexpr unsigned EvolutionItemStateMailbox = 4096 + 48;
inline constexpr unsigned EvolutionItemResultMailbox = 4096 + 52;
inline constexpr unsigned EvolutionItemMoveMailbox = 4096 + 56;
inline constexpr unsigned EvolutionItemChoiceMailbox = 4096 + 60;
inline constexpr uint32_t SkipLevelMove = UINT32_MAX;

inline constexpr bool IsEvolutionStone(unsigned item) {
    return (item >= 81 && item <= 85) || item == 849;
}

inline constexpr bool CanUseEvolutionStone(unsigned item, unsigned species, unsigned form) {
    switch (item) {
    case 81: return species == 30 || species == 33 || species == 35 || species == 39;
    case 82: return (species == 37 && form == 0) || species == 58 || (species == 133 && form == 0);
    case 83: return (species == 25 && form != 8) || (species == 133 && form == 0);
    case 84: return species == 61 || species == 90 || species == 120 || (species == 133 && form == 0);
    case 85: return species == 44 || species == 70 || species == 102;
    case 849: return (species == 27 || species == 37) && form == 1;
    default: return false;
    }
}
inline constexpr size_t TmBagPocket = 1;
inline constexpr size_t CandyBagPocket = 3;
inline constexpr size_t CandyRowSize = 16;
inline constexpr size_t CandyTableSize = 3172;
inline constexpr unsigned CandyTableMailbox = 512;
inline constexpr unsigned ItemMoveMailbox = 3684;
inline constexpr unsigned BattleItemQueueMailbox = 3696;
inline constexpr unsigned BattlePartyMovesMailbox = 3712;
inline constexpr uint8_t BattleItemNoTarget = 0xff;
inline constexpr unsigned BattleItemNoMove = 0xff;

// The game's contiguous TM01–TM60 move table, at the same offset in both builds.
inline constexpr uint64_t TmMovesOffset = 0xF834F4;

enum class MoveItem { None, Restore, Boost };

inline constexpr MoveItem MoveItemFor(unsigned id) {
    switch (id) {
    case 38: case 39: return MoveItem::Restore;
    case 51: case 53: return MoveItem::Boost;
    default: return MoveItem::None;
    }
}
inline constexpr unsigned ItemSpentMailbox = 448;

inline unsigned CandyCost(std::span<const uint8_t> table, unsigned id, unsigned species,
                          unsigned level, const std::array<unsigned, 6>& awakening) {
    if (table.size() != CandyTableSize)
        return 0;
    const auto rows = ReadLittleEndian<uint16_t>(table, 0);
    const auto cap = ReadLittleEndian<uint16_t>(table, 2);
    const size_t costs = 4 + size_t(rows) * CandyRowSize;
    if (cap != 200 || costs + cap * 8 != table.size())
        return 0;
    for (size_t row = 4; row < costs; row += CandyRowSize) {
        if (ReadLittleEndian<uint16_t>(table, row) != id)
            continue;
        const unsigned tier = table[row + 2];
        if (tier < 1 || tier > 4 || level < table[row + 3])
            return 0;
        bool matches = ReadLittleEndian<uint16_t>(table, row + 8) == 0xffff;
        for (size_t offset = 8; offset < CandyRowSize; offset += 2)
            matches |= ReadLittleEndian<uint16_t>(table, row + offset) == species;
        if (!matches)
            return 0;
        unsigned total = 0, stats = 0;
        for (size_t stat = 0; stat < awakening.size(); ++stat) {
            if (!(table[row + 4] & (1u << stat)) || awakening[stat] >= cap)
                continue;
            total += ReadLittleEndian<uint16_t>(table, costs + awakening[stat] * 8 + (tier - 1) * 2);
            ++stats;
        }
        const auto cost = stats ? total / stats : 0;
        return cost < 1000 ? cost : 0;
    }
    return 0;
}

inline constexpr unsigned EscapeRopeAllowedMailbox = 444;
inline constexpr unsigned SampleEscapeRopeMailbox = 452;

enum class BagFieldUse { None, Repel, Lure, EscapeRope, ExpShare };

inline constexpr BagFieldUse FieldUseFor(unsigned id) {
    switch (id) {
    case 76: case 77: case 79:
        return BagFieldUse::Repel;
    case 900: case 901: case 902:
        return BagFieldUse::Lure;
    case 78:
        return BagFieldUse::EscapeRope;
    case 216:
        return BagFieldUse::ExpShare;
    default:
        return BagFieldUse::None;
    }
}

enum class BagAction { Closed, Menu, Swap, Use, UseImmediate };

struct LiveBag {
    std::array<std::vector<BagItem>, BagPockets.size()> pockets;
    std::vector<std::string> names, descriptions;
    std::array<PartyItemEffect, 1058> party_items{};
    std::array<bool, 1058> party_items_read{}, hide_quantity{};
    std::vector<uint8_t> candy_table;
    uint64_t inventory{};
    BagItem source{}, destination{};
    std::array<bool, 1058> battle_medicine{};
    size_t selected{}, battle_selected{MedicineBagPocket}, source_row{};
    BagAction action{};
    int target{-1}, move_slot{-1};
    unsigned expected_move{};
    std::array<uint16_t, 60> tm_moves{};
    uint64_t target_address{};
    uint32_t target_seed{};
    bool ready{};

    void ClearTarget() {
        target = -1;
        move_slot = -1;
        expected_move = 0;
        target_address = 0;
        target_seed = 0;
    }

    void Close() {
        action = BagAction::Closed;
        source = {};
        destination = {};
        ClearTarget();
    }

    const BagItem* Find(unsigned id) const {
        const auto& items = pockets[selected];
        const auto it = std::ranges::find(items, id, &BagItem::id);
        return it == items.end() ? nullptr : &*it;
    }
};

inline void SampleLiveBag(LiveBag& bag, const EdenDsmodHostApi& host, uint64_t owner) {
    uint64_t item{}, check{}, medicine{};
    constexpr auto last = BagPockets.back();
    std::array<uint8_t, last.offset + last.capacity * sizeof(uint32_t)> bytes{};
    bag.ready = owner && host.read_memory(host.userdata, owner + BagOwnerOffset, &item, sizeof(item)) &&
                item && host.read_memory(host.userdata, item + BagFirstPocketOffset, &medicine, sizeof(medicine)) &&
                medicine == item + BagInventoryOffset &&
                host.read_memory(host.userdata, medicine, bytes.data(), bytes.size()) &&
                host.read_memory(host.userdata, owner + BagOwnerOffset, &check, sizeof(check)) && check == item;
    if (!bag.ready)
        return;
    bag.inventory = medicine;
    if (!bag.tm_moves.front())
        host.read_memory(host.userdata, host.main_base + TmMovesOffset,
                         bag.tm_moves.data(), sizeof(bag.tm_moves));
    if (bag.candy_table.empty())
        bag.candy_table = ReadDetailsFile(host, "romfs:/bin/app/heart_data/heart_data.bin", CandyTableSize);
    if (bag.names.empty()) {
        const auto names = ReadDetailsFile(host, "romfs:/bin/message/English/common/itemname.dat");
        if (!names.empty())
            sw_text::ReadDat(names.data(), names.size(), bag.names);
    }
    for (size_t pocket = 0; pocket < BagPockets.size(); ++pocket) {
        auto& items = bag.pockets[pocket];
        items.clear();
        const auto [offset, capacity] = BagPockets[pocket];
        for (size_t slot = 0; slot < capacity; ++slot) {
            const auto address = offset + slot * 4;
            const auto packed = ReadLittleEndian<uint32_t>(bytes, address);
            const unsigned id = packed & 0x7fff;
            const unsigned count = (packed >> 15) & 0x7fff;
            if (!id || id > 1057 || !count || count > 999)
                continue;
            if (pocket == GeneralBagPocket && !IsGeneralBagItem(id))
                continue;
            items.push_back({id, count, address, packed});
            if ((pocket == 0 || pocket == 1 || pocket == 2 || pocket == GeneralBagPocket) && !bag.party_items_read[id]) {
                char path[50];
                std::snprintf(path, sizeof(path), "romfs:/bin/pokelib/item/item%03u.dat", id);
                const auto data = ReadDetailsFile(host, path, 36);
                if (data.size() == 36) {
                    bag.party_items[id] = ReadPartyItemEffect(data);
                    bag.hide_quantity[id] = id == 126 || data[13] == 4 || data[13] == 7;
                    // The item table classifies medicine usable from the battle Bag as type 2.
                    bag.battle_medicine[id] = data[11] == 2;
                    bag.party_items_read[id] = true;
                }
            }
        }
    }
}

inline unsigned BagIcon(unsigned id, const LiveBag& bag, std::span<const uint8_t> moves) {
    if (id >= 328 && id <= 387) {
        constexpr std::array discs{328u, 329u, 330u, 332u, 333u, 334u, 335u, 338u,
                                   345u, 349u, 350u, 351u, 353u, 357u};
        const auto move = MoveData(moves, bag.tm_moves[id - 328]);
        if (!move.empty()) {
            for (const auto disc : discs) {
                const auto reference = MoveData(moves, bag.tm_moves[disc - 328]);
                if (!reference.empty() && reference[0] == move[0])
                    return disc;
            }
        }
        return 328;
    }
    if (id == 736 || id == 873)
        return 456;
    if (id >= 988 && id <= 1057)
        return 978;
    return id;
}

enum class BattleItemTarget { Party, Active, None };

inline constexpr BattleItemTarget BattleItemTargetFor(size_t pocket, unsigned id, bool double_battle) {
    if (pocket == MedicineBagPocket)
        return BattleItemTarget::Party;
    // Guard Spec. applies to the player's side. The remaining Battle Pocket
    // consumables apply to an individual battler.
    if (double_battle && id >= 56 && id <= 62)
        return BattleItemTarget::Active;
    return BattleItemTarget::None;
}

inline bool IsBattleBagItem(const LiveBag& bag, size_t pocket, unsigned id) {
    if (pocket == MedicineBagPocket)
        return bag.battle_medicine[id];
    // Guard Spec., Dire Hit and the six X items are the usable Bag commands
    // in the Battle Pocket. Mega Evolution has a separate Fight command.
    return pocket == BattleBagPocket && id >= 55 && id <= 62;
}

inline const BagItem* BattleBagRow(const LiveBag& bag, size_t row) {
    for (const auto& item : bag.pockets[bag.battle_selected]) {
        if (!IsBattleBagItem(bag, bag.battle_selected, item.id))
            continue;
        if (!row--)
            return &item;
    }
    return nullptr;
}

inline bool BagItemVisible(const LiveBag& bag, BagView view, size_t pocket, unsigned id) {
    if (view == BagView::Battle)
        return IsBattleBagItem(bag, pocket, id);
    if (view == BagView::Catch)
        return IsCatchBall(id) || IsCatchBerry(id);
    return true;
}

inline const BagItem* CatchBagRow(const LiveBag& bag, size_t row) {
    for (const auto& item : bag.pockets[CatchBagPocket]) {
        if (BagItemVisible(bag, BagView::Catch, CatchBagPocket, item.id) && !row--)
            return &item;
    }
    return nullptr;
}

template <typename IsDimmed>
void PublishLiveBag(const LiveBag& bag, const EdenDsmodHostApi& host, BagView view, std::span<const uint8_t> moves, IsDimmed is_dimmed) {
    const auto set = [&](const char* key, int64_t value) { host.publish_i64(host.userdata, key, value); };
    const auto selected = view == BagView::Catch ? CatchBagPocket :
                          view == BagView::Battle ? bag.battle_selected : bag.selected;
    const auto& items = bag.pockets[selected];
    set("bag_pocket", static_cast<int64_t>(selected));
    for (size_t pocket = 0; pocket < BagPockets.size(); ++pocket) {
        char key[24];
        std::snprintf(key, sizeof(key), "bag_selected_%zu", pocket);
        set(key, pocket == selected);
    }
    set("bag_unavailable", !bag.ready);
    size_t row = 0;
    if (bag.ready) {
        for (const auto& item : items) {
            if (!BagItemVisible(bag, view, selected, item.id))
                continue;
            char key[32], value[48], fallback[24];
            std::snprintf(key, sizeof(key), "bag_dimmed_%zu", row);
            set(key, is_dimmed(item));
            std::snprintf(key, sizeof(key), "bag_icon_%zu", row);
            std::snprintf(value, sizeof(value),
                          "%sitem_%04u^j", BallKeyPrefix.data(),
                          BagIcon(item.id, bag, moves));
            host.publish_text(host.userdata, key, value);
            std::snprintf(key, sizeof(key), "bag_name_%zu", row);
            std::snprintf(fallback, sizeof(fallback), "Item %u", item.id);
            host.publish_text(host.userdata, key, NameAt(bag.names, item.id, fallback));
            std::snprintf(key, sizeof(key), "bag_quantity_%zu", row);
            if (bag.hide_quantity[item.id])
                value[0] = 0;
            else
                std::snprintf(value, sizeof(value), "×%u", item.count);
            host.publish_text(host.userdata, key, value);
            ++row;
        }
    }
    set("bag_empty", bag.ready && !row);
    set("bag_count", static_cast<int64_t>(row));
}
} // namespace eevee
