// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_map_state.h"
#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace eevee {
// Diagnostic only: validate the actor and material before using either for rendering.
struct GroundProbe {
    struct Material { uint64_t ground, background; std::string name; };
    std::vector<Material> materials;
    std::string previous;
    MapClock::time_point next{};
    bool attempted{};
    uint64_t selected_background{};

    void Load(const EdenDsmodHostApi& host) {
        attempted = true;
        const auto bytes = ReadMapTable(host, "romfs:/bin/field/param/ground_attribute/ground_attribute_data.bin");
        if (bytes.empty()) return;
        try {
            for (const auto& row : dsmod_flat::Table(bytes).Tables(0)) {
                const auto entry = row.Child(0);
                const auto hash = entry.Scalar(0, 8);
                const auto background = entry.Scalar(4, 8);
                const auto field = entry.Field(3, 4);
                if (!hash || !background || !field) continue;
                const auto at = entry.Target(field);
                const auto length = dsmod_flat::Read(bytes, at, 4);
                if (length > 128 || at + 4 > bytes.size() || length > bytes.size() - at - 4) continue;
                materials.push_back({hash, background,
                    std::string(reinterpret_cast<const char*>(bytes.data() + at + 4), length)});
            }
        } catch (const std::runtime_error&) { materials.clear(); }
        if (materials.empty()) attempted = false;
        if (host.log && !materials.empty()) {
            char message[128];
            std::snprintf(message, sizeof(message), "Eevee ground probe: loaded %zu material records", materials.size());
            host.log(host.userdata, EDEN_DSMOD_LOG_INFO, message);
        }
    }

    void Sample(const EdenDsmodHostApi& host, uint64_t player, MapClock::time_point now) {
        if (now < next || !player || !host.log) return;
        next = now + std::chrono::seconds(2);
        if (!attempted) Load(host);
        if (materials.empty()) return;
        uint64_t manager{}, entries{}, count{};
        if (!ReadMapMemory(host, player + 0x90, manager) || !manager ||
            !ReadMapMemory(host, manager + 0x130, entries) || !entries ||
            !ReadMapMemory(host, manager + 0x138, count) || count > 512) return;
        std::string result;
        unsigned matches{}; uint64_t selected{}; bool ambiguous{};
        for (uint64_t i = 0; i < count; ++i) {
            uint64_t actor{}, ground{}; uint32_t state{};
            if (!ReadMapMemory(host, entries + 8 * i, actor) || !actor ||
                !ReadMapMemory(host, actor + 0x2e0, ground) || !ground ||
                !ReadMapMemory(host, actor + 0xb20, state)) continue;
            const auto found = std::ranges::find(materials, ground, &Material::ground);
            if (found == materials.end() || state != 0) continue;
            if (!selected) selected = found->background;
            else if (selected != found->background) ambiguous = true;
            if (matches >= 12) continue;
            char item[200];
            std::snprintf(item, sizeof(item), "%s%llu:%s/%016llx/state=%u", matches ? ", " : "",
                          static_cast<unsigned long long>(i), found->name.c_str(),
                          static_cast<unsigned long long>(found->background), state);
            result += item;
            ++matches;
        }
        selected_background = ambiguous ? 0 : selected;
        if (result.empty()) result = "no recognized actor materials";
        if (result != previous) {
            previous = result;
            const auto message = std::string("Eevee ground probe: ") + result;
            host.log(host.userdata, EDEN_DSMOD_LOG_INFO, message.c_str());
        }
    }
};
} // namespace eevee
