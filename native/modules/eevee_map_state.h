// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_party_icons.h"
#include "eevee_environment.h"
#include "flatbuffer_table.h"
#include "sw_text.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace eevee {
using MapClock = std::chrono::steady_clock;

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

inline constexpr unsigned MapDexSpecies = 809;
using MapDexBits = std::array<uint8_t, (MapDexSpecies + 7) / 8>;

struct MapEncounter {
    unsigned species, form;
};

struct MapPlace {
    uint64_t zone{}, second_zone{};
    uint16_t anchor{}, anchor_count{};
    size_t arrival_flag{};
    std::string label;
    uint16_t guide{};
    uint32_t kind{};
    std::vector<MapEncounter> encounters{};
};

struct LiveMap {
    std::array<MapPlace, 43> places{};
    std::vector<std::pair<uint64_t, uint16_t>> indoor_anchors;
    std::vector<std::pair<uint64_t, Environment>> environments;
    Environment environment = Environment::Neutral;
    std::array<uint8_t, 16> arrivals{};
    uint16_t player_anchor = MapAnchors.size();
    uint16_t pin_anchor = MapAnchors.size();
    MapAnchor pin_from{}, pin_to{};
    MapClock::time_point pin_started{}, pin_last_seen{};
    int info_place = -1;
    bool info_on_left{};
    MapAnchor info_cursor{};
    std::vector<std::string> place_names, guides, encounter_names;
    MapDexBits seen{}, caught{};
    bool encounters_loaded{}, dex_valid{};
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
                 map.arrivals.size() * 8, std::string(name(36)),
                 ReadLittleEndian<uint16_t>(record, 60), ReadLittleEndian<uint32_t>(record, 0)};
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
    map.environments.clear();
    return ReadMapNames(zones, [&](size_t, uint64_t hash, std::string_view zone) {
        const auto environment = ClassifyEnvironment(zone);
        if (environment != Environment::Neutral) map.environments.emplace_back(hash, environment);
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

inline bool ReadEnvironment(LiveMap& map, const EdenDsmodHostApi& host, uint64_t player) {
    uint64_t field{}; unsigned count{}; std::array<uint64_t, 10> entries{};
    if (!player || !ReadMapMemory(host, player + 0xb8, field) || !field ||
        !ReadMapMemory(host, field + 0x378, count) || !count || count > entries.size() ||
        !host.read_memory(host.userdata, field + 0x328, entries.data(), count * sizeof(uint64_t))) return false;
    Environment best = Environment::Neutral; bool any = false;
    for (unsigned i = 0; i < count; ++i) {
        uint64_t hash{};
        if (!entries[i] || !ReadMapMemory(host, entries[i] + 0x3c0, hash) || !hash) continue;
        any = true;
        const auto found = std::ranges::find(map.environments, hash, &std::pair<uint64_t, Environment>::first);
        if (found != map.environments.end() && EnvironmentPriority(found->second) > EnvironmentPriority(best)) best = found->second;
    }
    if (any) map.environment = best;
    return any;
}

inline bool LoadMapEncounters(LiveMap& map, const EdenDsmodHostApi& host) {
    const auto data = ReadMapTable(host, "romfs:/bin/field/param/encount/encount_data_e.bin");
    if (data.empty())
        return false;

    std::array<std::vector<MapEncounter>, std::tuple_size_v<decltype(map.places)>> encounters;
    try {
        for (const auto& zone : dsmod_flat::Table(data).Tables(0)) {
            const auto hash = zone.Scalar(0, 8);
            if (!hash)
                continue;
            auto place = std::ranges::find_if(map.places, [&](const MapPlace& entry) {
                return hash == entry.zone || hash == entry.second_zone;
            });
            if (place == map.places.end()) {
                const auto parent = std::ranges::find(map.indoor_anchors, hash,
                                                      &std::pair<uint64_t, uint16_t>::first);
                if (parent != map.indoor_anchors.end())
                    place = std::ranges::find(map.places, parent->second, &MapPlace::anchor);
            }
            if (place == map.places.end())
                continue;

            // Each wild encounter type has its own rate and slot vector.
            constexpr std::pair<unsigned, unsigned> terrain_fields[]{{6, 10}, {14, 18}, {37, 41}};
            auto& entries = encounters[place - map.places.begin()];
            for (const auto& [rate, slots] : terrain_fields) {
                if (!zone.Scalar(rate, 4))
                    continue;
                for (const auto& slot : zone.Tables(slots)) {
                    const auto species = static_cast<unsigned>(slot.Scalar(1, 4));
                    const auto form = static_cast<unsigned>(slot.Scalar(2, 2));
                    if (!slot.Scalar(0, 4) || species == 0 || species > MapDexSpecies ||
                        std::ranges::find(entries, species, &MapEncounter::species) != entries.end())
                        continue;
                    entries.push_back({species, form});
                }
            }
        }
    } catch (const std::runtime_error&) {
        return false;
    }

    for (size_t i = 0; i < encounters.size(); ++i) {
        std::ranges::sort(encounters[i], {}, &MapEncounter::species);
        map.places[i].encounters = std::move(encounters[i]);
    }
    return true;
}

inline bool ReadMapDex(LiveMap& map, const EdenDsmodHostApi& host, uint64_t player_owner) {
    uint64_t dex{};
    if (!player_owner || !ReadMapMemory(host, player_owner + 0x88, dex) || !dex ||
        !ReadMapMemory(host, dex + 0xdc, map.caught))
        return false;

    // The game's seen check combines four gender and appearance banks.
    map.seen.fill(0);
    for (unsigned bank = 0; bank < 4; ++bank) {
        MapDexBits seen{};
        if (!ReadMapMemory(host, dex + 0x144 + 0x8c * bank, seen))
            return false;
        for (size_t i = 0; i < seen.size(); ++i)
            map.seen[i] |= seen[i];
    }
    return true;
}

inline bool MapArrived(const LiveMap& map, const MapPlace& place) {
    const auto index = place.arrival_flag;
    return map.discovery_valid && (map.arrivals[index / 8] & (1 << (index % 8)));
}

inline void SampleLiveMap(LiveMap& map, const EdenDsmodHostApi& host, uint64_t player,
                          uint64_t player_owner) {
    map.player_anchor = MapAnchors.size();
    map.discovery_valid = false;
    map.dex_valid = false;
    if (!player)
        return;
    if (!map.configured)
        map.configured = LoadLiveMap(map, host);
    if (!map.configured)
        return;

    map.player_anchor = ReadMapAnchor(map, host, player);
    ReadEnvironment(map, host, player);
    // The game's event flag reader starts at +0xff8, with system flags at bit 0x80.
    uint64_t flag_work{}, system_table{};
    map.discovery_valid = player_owner && ReadMapMemory(host, player_owner + 0x80, flag_work) &&
                          flag_work && ReadMapMemory(host, flag_work + 0x1978, system_table) &&
                          system_table && ReadMapMemory(host, flag_work + 0x1008, map.arrivals);
    if (map.info_place >= 0 && MapArrived(map, map.places[map.info_place]))
        map.dex_valid = ReadMapDex(map, host, player_owner);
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

inline void PublishMapEncounters(LiveMap& map, const EdenDsmodHostApi& host, bool visited) {
    if (visited && !map.encounters_loaded)
        map.encounters_loaded = LoadMapEncounters(map, host);
    const auto* entries = visited ? &map.places[map.info_place].encounters : nullptr;
    const auto count = entries ? entries->size() : 0;
    host.publish_i64(host.userdata, "map.encounters.place", map.info_place + 1);
    host.publish_i64(host.userdata, "map.encounters.left", map.info_on_left ? count : 0);
    host.publish_i64(host.userdata, "map.encounters.right", map.info_on_left ? 0 : count);
    bool complete = count > 0 && map.dex_valid;

    if (count && map.encounter_names.empty()) {
        const auto data = ReadMapTable(host, "romfs:/bin/message/English/common/monsname.dat");
        if (!data.empty() && !sw_text::ReadDat(data.data(), data.size(), map.encounter_names))
            map.encounter_names.clear();
    }
    for (size_t i = 0; i < count; ++i) {
        const auto [species, form] = (*entries)[i];
        const auto bit = species - 1;
        const auto has = [&](const MapDexBits& bits) {
            return map.dex_valid && (bits[bit / 8] & (1 << (bit % 8)));
        };
        const bool caught = has(map.caught);
        complete = complete && caught;
        const bool known = caught || has(map.seen);
        char key[48], sprite[48]{};
        if (known)
            std::snprintf(sprite, sizeof(sprite), "module:eevee:%03u_%02us", species, form);
        const char* name = known && species < map.encounter_names.size()
            ? map.encounter_names[species].c_str() : "???";
        std::snprintf(key, sizeof(key), "map.encounters.icon.%zu", i);
        host.publish_text(host.userdata, key, sprite);
        std::snprintf(key, sizeof(key), "map.encounters.name.%zu", i);
        host.publish_text(host.userdata, key, name);
        std::snprintf(key, sizeof(key), "map.encounters.dim.%zu", i);
        host.publish_i64(host.userdata, key, known && !caught);
    }
    host.publish_i64(host.userdata, "map.info.complete", complete);
}

inline void PublishMapInfo(LiveMap& map, const EdenDsmodHostApi& host) {
    const bool open = map.info_place >= 0;
    const bool visited = open && MapArrived(map, map.places[map.info_place]);
    PublishMapEncounters(map, host, visited);
    host.publish_i64(host.userdata, "map.info.open", open);
    host.publish_i64(host.userdata, "map.info.visited", visited);
    if (!open)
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
    if (visited)
        read_messages("romfs:/bin/message/English/common/townmap.tbl",
                      "romfs:/bin/message/English/common/townmap.dat", map.guide_keys, map.guides);
    const auto& place = map.places[map.info_place];
    const auto name = FindMapText(map.place_keys, map.place_names, "PLACENAME_" + place.label);
    char guide_key[24];
    std::snprintf(guide_key, sizeof(guide_key), "TM_GUIDE_%02u", unsigned(place.guide));
    auto description = visited ? FindMapText(map.guide_keys, map.guides, guide_key) : std::string{};
    for (size_t pos = 0; (pos = description.find("\\n", pos)) != std::string::npos; ++pos)
        description.replace(pos, 2, " ");
    // Match the location kind and discovery state to the six original window badge variants.
    const auto kind = std::min(place.kind, uint32_t{2});
    host.publish_i64(host.userdata, "map.info.x", map.info_on_left ? 0 : 620);
    host.publish_i64(host.userdata, "map.info.badge", 2 * kind + !visited);
    host.publish_i64(host.userdata, "map.info.cursor.x", map.info_cursor.x);
    host.publish_i64(host.userdata, "map.info.cursor.y", map.info_cursor.y);
    host.publish_text(host.userdata, "map.info.name", name.c_str());
    host.publish_text(host.userdata, "map.info.description", description.c_str());
}

inline MapAnchor MapPinPosition(const LiveMap& map, MapClock::time_point now) {
    constexpr auto duration = std::chrono::milliseconds(360);
    const auto elapsed = std::chrono::duration<double>(now - map.pin_started);
    const auto t = std::clamp(elapsed / duration, 0.0, 1.0);
    const auto ease = t * t * (3.0 - 2.0 * t);
    return {static_cast<int>(std::lround(std::lerp(map.pin_from.x, map.pin_to.x, ease))),
            static_cast<int>(std::lround(std::lerp(map.pin_from.y, map.pin_to.y, ease)))};
}

inline void PublishMapPin(LiveMap& map, const EdenDsmodHostApi& host, MapClock::time_point now) {
    // Area transfers can briefly clear the field context before the next anchor appears.
    if (now - map.pin_last_seen > std::chrono::milliseconds(900))
        map.pin_anchor = MapAnchors.size();

    if (map.player_anchor < MapAnchors.size()) {
        map.pin_last_seen = now;
        if (map.pin_anchor != map.player_anchor) {
            const auto [x, y] = MapAnchors[map.player_anchor];
            constexpr double scale = 926.0 / 655.0;
            // Use the same crop as the art. Keep the entire pin inside the viewport.
            const MapAnchor destination{
                static_cast<int>(std::clamp(std::lround(13 + (x - 43) * scale), 48L, 1192L)),
                static_cast<int>(std::clamp(std::lround(13 + (y - 17) * scale), 48L, 904L)),
            };
            map.pin_from = map.pin_anchor < MapAnchors.size() ? MapPinPosition(map, now) : destination;
            map.pin_to = destination;
            map.pin_started = now;
            map.pin_anchor = map.player_anchor;
        }
    }

    const bool visible = map.pin_anchor < MapAnchors.size();
    host.publish_i64(host.userdata, "map.player.valid", visible);
    if (visible) {
        const auto [x, y] = MapPinPosition(map, now);
        host.publish_i64(host.userdata, "map.player.x", x);
        host.publish_i64(host.userdata, "map.player.y", y);
    }
}

inline void PublishLiveMap(LiveMap& map, const EdenDsmodHostApi& host, MapClock::time_point now) {
    for (size_t i = 0; i < map.places.size(); ++i) {
        const bool visited = MapArrived(map, map.places[i]);
        char key[32];
        std::snprintf(key, sizeof(key), "map.arrived.%zu", i);
        host.publish_i64(host.userdata, key, visited);
    }
    PublishMapPin(map, host, now);
}
} // namespace eevee
