// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_icons.h"
#include "sw_text.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace eevee {
struct MapAnchor {
    int x, y;
};

// B_bound_00 through B_bound_47 in the Town Map layout, with the player sprite offset.
inline constexpr std::array<MapAnchor, 48> MapAnchors{{
    {180, 461},
    {180, 341},
    {180, 141},
    {500, 101},
    {660, 221},
    {500, 381},
    {380, 221},
    {420, 541},
    {180, 621},
    {100, 101},
    {500, 221},
    {180, 401},
    {180, 281},
    {180, 181},
    {260, 141},
    {300, 101},
    {420, 101},
    {500, 161},
    {500, 301},
    {440, 221},
    {580, 221},
    {580, 101},
    {660, 181},
    {660, 101},
    {580, 381},
    {660, 341},
    {620, 461},
    {540, 501},
    {480, 541},
    {300, 221},
    {260, 381},
    {320, 541},
    {420, 601},
    {360, 621},
    {240, 621},
    {180, 541},
    {120, 341},
    {100, 261},
    {100, 141},
    {500, 41},
    {560, 21},
    {180, 221},
    {340, 101},
    {660, 141},
    {700, 181},
    {220, 181},
    {300, 621},
    {100, 181},
}};

struct MapPlace {
    uint64_t zone{}, second_zone{};
    uint16_t anchor{}, anchor_count{};
    size_t arrival_flag{};
    std::string label, picture;
    uint16_t guide{};
    uint32_t kind{};
};

struct LiveMap {
    std::array<MapPlace, 43> places{};
    std::vector<std::pair<uint64_t, uint16_t>> indoor_anchors;
    std::array<uint8_t, 16> arrivals{};
    uint16_t player_anchor = MapAnchors.size();
    int info_place = -1;
    bool info_on_left{};
    std::vector<std::string> place_names, guides;
    std::vector<sw_text::TblEntry> place_keys, guide_keys;
    bool configured{}, discovery_valid{}, logged{};
};

inline uint64_t MapZoneHash(std::string_view name) {
    if (name.empty())
        return 0;
    uint64_t result = 0xcbf29ce484222645ULL;
    for (const unsigned char c : name)
        result = (result ^ c) * 0x100000001b3ULL;
    return result;
}

inline std::vector<uint8_t> ReadMapTable(const EdenDsmodHostApi& host, const char* path) {
    if (!host.read_romfs)
        return {};
    const auto size = host.read_romfs(host.userdata, path, 0, nullptr, 0);
    if (size == 0 || size > 64 * 1024)
        return {};
    std::vector<uint8_t> bytes(size);
    if (host.read_romfs(host.userdata, path, 0, bytes.data(), size) != size)
        return {};
    return bytes;
}

template <typename Visitor>
bool ReadMapNames(std::span<const uint8_t> table, Visitor&& visit) {
    if (table.size() < 8 || std::memcmp(table.data(), "AHTB", 4) != 0)
        return false;
    const auto count = ReadLittleEndian<uint32_t>(table, 4);
    size_t pos = 8;
    for (unsigned i = 0; i < count; ++i) {
        if (!Contains(table, pos, 10))
            return false;
        const auto hash = ReadLittleEndian<uint64_t>(table, pos);
        const auto length = ReadLittleEndian<uint16_t>(table, pos + 8);
        pos += 10;
        if (length == 0 || !Contains(table, pos, length) || table[pos + length - 1] != 0)
            return false;
        visit(i, hash, std::string_view(reinterpret_cast<const char*>(table.data() + pos), length - 1));
        pos += length;
    }
    return pos == table.size();
}

// Indoor zones have no separate Town Map point. Resolve them to their parent
// town, route, or the dungeon entrance used by the game's map.
inline uint64_t ParentMapZone(std::string_view zone) {
    const auto named_zone = [&](std::string_view prefix, std::string_view parent) {
        return zone.starts_with(prefix) ? MapZoneHash(parent) : uint64_t{0};
    };
    constexpr std::pair<std::string_view, std::string_view> interiors[]{
        {"r004d", "r004d0101"}, {"r010d", "r010d0101"}, {"r010r", "r010r0101"},
        {"r011d", "r011d0101"}, {"r020d", "r020d0101"}, {"r023d", "r023d0101"},
        {"s001", "town006"}, {"safari", "town008"}, {"gogo_", "town008"},
    };
    for (const auto& [prefix, parent] : interiors) {
        if (const auto hash = named_zone(prefix, parent))
            return hash;
    }
    if (zone.size() < 5 || !std::ranges::all_of(zone.substr(1, 3), [](char c) {
            return c >= '0' && c <= '9';
        }))
        return 0;
    if (zone.front() == 't')
        return MapZoneHash(std::string("town") + std::string(zone.substr(1, 3)));
    if (zone.front() == 'r') {
        const std::string route = std::string("road") + std::string(zone.substr(1, 3));
        // These mapped routes use separate zone names for each segment.
        if (route == "road002" || route == "road004" || route == "road010" ||
            route == "road011" || route == "road015" || route == "road016" || route == "road018")
            return MapZoneHash(route + "_1");
        return MapZoneHash(route);
    }
    return 0;
}

inline bool LoadLiveMap(LiveMap& map, const EdenDsmodHostApi& host) {
    const auto data = ReadMapTable(host, "romfs:/bin/app/townmap/bin/beluga_townmap_data.bin");
    const auto flags = ReadMapTable(host, "romfs:/bin/flagwork/system_flags.tbl");
    const auto zones = ReadMapTable(host, "romfs:/bin/field/param/placement/table/ZoneNameHashTable.tbl");
    constexpr size_t record_size = 72;
    if (data.size() != map.places.size() * record_size)
        return false;

    for (size_t i = 0; i < map.places.size(); ++i) {
        const auto record = std::span{data}.subspan(i * record_size, record_size);
        const auto name = [&](size_t offset) {
            const auto* begin = reinterpret_cast<const char*>(record.data() + offset);
            return std::string_view(begin, std::find(begin, begin + 16, '\0') - begin);
        };
        const auto arrived = std::string("FSYS_ARRIVE_") + std::string(name(36));
        auto& place = map.places[i];
        place = {MapZoneHash(name(4)), MapZoneHash(name(20)),
                 ReadLittleEndian<uint16_t>(record, 52), ReadLittleEndian<uint16_t>(record, 54),
                 map.arrivals.size() * 8, std::string(name(36)), {},
                 ReadLittleEndian<uint16_t>(record, 60), ReadLittleEndian<uint32_t>(record, 0)};
        if (i < 36) {
            place.picture = place.label;
            for (auto& c : place.picture) {
                if (c >= 'A' && c <= 'Z')
                    c = char(c - 'A' + 'a');
            }
            if (i < 11)
                place.picture += "_0";
        } else {
            place.picture = i == 36 ? "r002g0101" : name(4);
        }
        if (!place.zone || !place.anchor_count || place.anchor_count > 2 ||
            place.anchor + place.anchor_count > MapAnchors.size())
            return false;
        if (!ReadMapNames(flags, [&](size_t index, uint64_t, std::string_view flag) {
                if (flag == arrived)
                    place.arrival_flag = index;
            }) || place.arrival_flag >= map.arrivals.size() * 8)
            return false;
    }

    map.indoor_anchors.clear();
    return ReadMapNames(zones, [&](size_t, uint64_t hash, std::string_view zone) {
        if (const auto parent = ParentMapZone(zone)) {
            for (const auto& place : map.places) {
                if (place.zone == parent || place.second_zone == parent) {
                    map.indoor_anchors.emplace_back(hash, place.anchor);
                    break;
                }
            }
        }
    });
}

template <typename T>
bool ReadMapMemory(const EdenDsmodHostApi& host, uint64_t address, T& value) {
    return address && host.read_memory(host.userdata, address, &value, sizeof(value));
}

inline uint16_t ReadMapAnchor(const LiveMap& map, const EdenDsmodHostApi& host, uint64_t player) {
    // PlayerGetZoneID follows the player's field context to its active zones.
    uint64_t field{};
    unsigned count{};
    std::array<uint64_t, 10> entries{}, hashes{};
    if (!player || !ReadMapMemory(host, player + 0xb8, field) || !field ||
        !ReadMapMemory(host, field + 0x378, count) || count == 0 || count > entries.size() ||
        !host.read_memory(host.userdata, field + 0x328, entries.data(), count * sizeof(uint64_t)))
        return MapAnchors.size();
    for (unsigned i = 0; i < count; ++i) {
        if (entries[i])
            ReadMapMemory(host, entries[i] + 0x3c0, hashes[i]);
    }
    const auto active = std::span{hashes}.first(count);
    for (const auto& place : map.places) {
        if (place.anchor_count == 2 && place.second_zone &&
            std::ranges::find(active, place.second_zone) != active.end())
            return place.anchor + 1;
        if (std::ranges::find(active, place.zone) != active.end())
            return place.anchor;
    }
    for (const auto hash : active) {
        const auto indoor = std::ranges::find(map.indoor_anchors, hash,
                                              &std::pair<uint64_t, uint16_t>::first);
        if (indoor != map.indoor_anchors.end())
            return indoor->second;
    }
    return MapAnchors.size();
}

inline void SampleLiveMap(LiveMap& map, const EdenDsmodHostApi& host, uint64_t player,
                          uint64_t player_owner) {
    map.player_anchor = MapAnchors.size();
    map.discovery_valid = false;
    if (!player)
        return;
    if (!map.configured)
        map.configured = LoadLiveMap(map, host);
    if (!map.configured)
        return;

    map.player_anchor = ReadMapAnchor(map, host, player);
    // The game's event flag reader starts at +0xff8, with system flags at bit 0x80.
    uint64_t flag_work{}, system_table{};
    map.discovery_valid = player_owner && ReadMapMemory(host, player_owner + 0x80, flag_work) &&
                          flag_work && ReadMapMemory(host, flag_work + 0x1978, system_table) &&
                          system_table && ReadMapMemory(host, flag_work + 0x1008, map.arrivals);
    if (!map.logged && map.discovery_valid && map.player_anchor < MapAnchors.size()) {
        host.log(host.userdata, EDEN_DSMOD_LOG_INFO, "Eevee Map: sampled current zone and discovery flags");
        map.logged = true;
    }
}

inline std::string FindMapText(const std::vector<sw_text::TblEntry>& keys,
                               const std::vector<std::string>& values, std::string_view label) {
    const auto found = std::ranges::find(keys, label, &sw_text::TblEntry::name);
    const auto index = static_cast<size_t>(found - keys.begin());
    return found != keys.end() && index < values.size() ? values[index] : std::string{};
}

inline bool MapArrived(const LiveMap& map, const MapPlace& place) {
    const auto index = place.arrival_flag;
    return map.discovery_valid && (map.arrivals[index / 8] & (1 << (index % 8)));
}

inline void PublishMapInfo(LiveMap& map, const EdenDsmodHostApi& host) {
    host.publish_i64(host.userdata, "map.info.open", map.info_place >= 0);
    if (map.info_place < 0)
        return;

    const auto read_messages = [&](const char* tbl, const char* dat, auto& keys, auto& values) {
        if (!keys.empty() && !values.empty())
            return;
        const auto table = ReadMapTable(host, tbl);
        const auto text = ReadMapTable(host, dat);
        if (text.empty() || table.empty() ||
            !sw_text::ReadTbl(table.data(), table.size(), keys) ||
            !sw_text::ReadDat(text.data(), text.size(), values)) {
            keys.clear();
            values.clear();
        }
    };
    read_messages("romfs:/bin/message/English/common/place_name.tbl",
                  "romfs:/bin/message/English/common/place_name.dat", map.place_keys, map.place_names);
    read_messages("romfs:/bin/message/English/common/townmap.tbl",
                  "romfs:/bin/message/English/common/townmap.dat", map.guide_keys, map.guides);
    const auto& place = map.places[map.info_place];
    const auto name = FindMapText(map.place_keys, map.place_names, "PLACENAME_" + place.label);
    char guide_key[24];
    std::snprintf(guide_key, sizeof(guide_key), "TM_GUIDE_%02u", unsigned(place.guide));
    auto description = FindMapText(map.guide_keys, map.guides, guide_key);
    for (size_t pos = 0; (pos = description.find("\\n", pos)) != std::string::npos; ++pos)
        description.replace(pos, 2, " ");
    const auto icon = "romfs:/bin/app/townmap/bin/town_map_00.arc#timg/__Combined.bntx#" +
                      place.picture + "^q";
    // The Town Map window uses badge 01 for routes, 02 for towns, and 03 for dungeons.
    const char* badge_type = place.kind == 0 ? "02" : place.kind == 1 ? "01" : "03";
    const auto badge = std::string("romfs:/bin/app/townmap/bin/town_map_00.arc#timg/__Combined.bntx#town_map_win_icon_") +
                       badge_type + (MapArrived(map, place) ? "^u" : "_un^u");
    host.publish_i64(host.userdata, "map.info.x", map.info_on_left ? 0 : 620);
    host.publish_text(host.userdata, "map.info.badge", badge.c_str());
    host.publish_text(host.userdata, "map.info.name", name.c_str());
    host.publish_text(host.userdata, "map.info.description", description.c_str());
    host.publish_text(host.userdata, "map.info.icon", icon.c_str());
}

inline void PublishLiveMap(const LiveMap& map, const EdenDsmodHostApi& host) {
    for (size_t i = 0; i < map.places.size(); ++i) {
        const bool visited = MapArrived(map, map.places[i]);
        char key[32];
        std::snprintf(key, sizeof(key), "map.arrived.%zu", i);
        host.publish_i64(host.userdata, key, visited);
    }
    const bool valid = map.player_anchor < MapAnchors.size();
    host.publish_i64(host.userdata, "map.player.valid", valid);
    if (valid) {
        const auto [x, y] = MapAnchors[map.player_anchor];
        constexpr double scale = 926.0 / 655.0;
        // Use the same crop as the art. Keep the entire pin inside the viewport.
        const auto px = std::clamp(std::lround(13 + (x - 43) * scale), 48L, 1192L);
        const auto py = std::clamp(std::lround(13 + (y - 17) * scale), 48L, 904L);
        host.publish_i64(host.userdata, "map.player.x", px);
        host.publish_i64(host.userdata, "map.player.y", py);
    }
}
} // namespace eevee
