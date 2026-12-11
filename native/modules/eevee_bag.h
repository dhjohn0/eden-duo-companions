// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_details.h"

namespace eevee {
struct BagPocket {
    size_t offset;
    size_t capacity;
};

// Offsets within MyItem's packed inventory. Keep the display order in eevee_widgets.py.
inline constexpr std::array<BagPocket, 6> BagPockets{{
    {0x000, 60}, {0x0f0, 108}, {0x5c0, 150}, {0x2a0, 200}, {0x818, 50}, {0x8e0, 150},
}};

struct BagItem {
    unsigned id, count;
    bool operator==(const BagItem&) const = default;
};

struct LiveBag {
    std::array<std::vector<BagItem>, BagPockets.size()> pockets;
    std::vector<std::string> names;
    std::vector<BagItem> published_items;
    size_t selected{}, published_selection = BagPockets.size();
    bool ready{}, published_ready{};
};

inline void SampleLiveBag(LiveBag& bag, const EdenDsmodHostApi& host, uint64_t owner) {
    constexpr uint64_t my_item = 0x68, inventory = 0x54, first_pocket = 0xde8;
    uint64_t item{}, check{}, medicine{};
    std::array<uint8_t, 0xb38> bytes{};
    bag.ready = owner && host.read_memory(host.userdata, owner + my_item, &item, sizeof(item)) &&
                item && host.read_memory(host.userdata, item + first_pocket, &medicine, sizeof(medicine)) &&
                medicine == item + inventory &&
                host.read_memory(host.userdata, medicine, bytes.data(), bytes.size()) &&
                host.read_memory(host.userdata, owner + my_item, &check, sizeof(check)) && check == item;
    if (!bag.ready)
        return;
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
            const auto packed = ReadLittleEndian<uint32_t>(bytes, offset + slot * 4);
            const unsigned id = packed & 0x7fff;
            const unsigned count = (packed >> 15) & 0x7fff;
            if (id && id <= 1057 && count && count <= 999)
                items.push_back({id, count});
        }
    }
}

inline unsigned BagIcon(unsigned id) {
    // The shared archive has representative discs and species candy artwork.
    if (id >= 328 && id <= 387) {
        constexpr std::array discs{328u, 329u, 330u, 332u, 333u, 334u, 335u, 338u,
                                   345u, 349u, 350u, 351u, 353u, 357u};
        return std::ranges::find(discs, id) != discs.end() ? id : 328;
    }
    if (id >= 988 && id <= 1057)
        return 978;
    return id;
}

inline void PublishLiveBag(LiveBag& bag, const EdenDsmodHostApi& host) {
    const auto set = [&](const char* key, int64_t value) { host.publish_i64(host.userdata, key, value); };
    const auto& items = bag.pockets[bag.selected];
    // Publish atomically within this sample, and avoid rebuilding bindings for unchanged rows.
    const bool selection_changed = bag.selected != bag.published_selection;
    if (selection_changed) {
        set("bag_pocket", static_cast<int64_t>(bag.selected));
        for (size_t pocket = 0; pocket < BagPockets.size(); ++pocket) {
            char key[24];
            std::snprintf(key, sizeof(key), "bag_selected_%zu", pocket);
            set(key, pocket == bag.selected);
        }
    }
    if (!selection_changed && bag.ready == bag.published_ready &&
        (!bag.ready || items == bag.published_items))
        return;
    bag.published_selection = bag.selected;
    bag.published_ready = bag.ready;
    set("bag_unavailable", !bag.ready);
    set("bag_empty", bag.ready && items.empty());
    set("bag_count", bag.ready ? static_cast<int64_t>(items.size()) : 0);
    if (!bag.ready)
        return;
    bag.published_items = items;
    for (size_t row = 0; row < items.size(); ++row) {
        const auto [id, count] = items[row];
        char key[32], value[128], fallback[24];
        std::snprintf(key, sizeof(key), "bag_icon_%zu", row);
        std::snprintf(value, sizeof(value),
                      "romfs:/bin/app/icon_item/itemdummy.arc#timg/__Combined.bntx#item_%04u^j",
                      BagIcon(id));
        host.publish_text(host.userdata, key, value);
        std::snprintf(key, sizeof(key), "bag_name_%zu", row);
        std::snprintf(fallback, sizeof(fallback), "Item %u", id);
        host.publish_text(host.userdata, key, NameAt(bag.names, id, fallback));
        std::snprintf(key, sizeof(key), "bag_quantity_%zu", row);
        std::snprintf(value, sizeof(value), "×%u", count);
        host.publish_text(host.userdata, key, value);
    }
}
} // namespace eevee
