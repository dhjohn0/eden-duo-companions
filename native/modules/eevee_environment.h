// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "eevee_page_style.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

namespace eevee {
enum class Environment : unsigned { Neutral, Outdoor, Forest, Indoor, Cave, Water, Beach };
using Palette = std::array<uint32_t, 3>;
inline constexpr std::array<Palette, 7> EnvironmentalPalettes{{
    {0x343735, 0x454946, 0x303534}, {0x30483A, 0x495B46, 0x34483B},
    {0x263E32, 0x3C5339, 0x293C32}, {0x3D4041, 0x525452, 0x383D3D},
    {0x493D34, 0x5B4A3D, 0x403831}, {0x2D4650, 0x405B60, 0x30464A},
    {0x594B39, 0x6A5A43, 0x4C4336}
}};
inline Environment ClassifyEnvironment(std::string_view z) {
    if (z.starts_with("forest")) return Environment::Forest;
    if (z.starts_with("r004d") || z.starts_with("r010d") || z.starts_with("r011d") ||
        z.starts_with("r020d") || z.starts_with("r023d") || z.starts_with("t004d"))
        return Environment::Cave;
    if (z.starts_with("road020") || z.starts_with("road021")) return Environment::Water;
    if (z.starts_with("road019")) return Environment::Beach;
    if (z.starts_with("town") || z.starts_with("road") || z.starts_with("safari")) return Environment::Outdoor;
    if ((z.size() >= 5 && (z[0] == 't' || z[0] == 'r') &&
         z[1] >= '0' && z[1] <= '9' && z[2] >= '0' && z[2] <= '9' &&
         z[3] >= '0' && z[3] <= '9') || z.starts_with("underground") ||
         z.starts_with("s001") || z.starts_with("gogo_")) return Environment::Indoor;
    return Environment::Neutral;
}
inline int EnvironmentPriority(Environment e) {
    switch (e) {
    case Environment::Cave: case Environment::Forest: case Environment::Water: case Environment::Beach: return 3;
    case Environment::Indoor: return 2;
    case Environment::Outdoor: return 1;
    default: return 0;
    }
}
struct EnvironmentalBackground {
    using Clock = std::chrono::steady_clock;
    Palette from = EnvironmentalPalettes[0], current = from, to = from;
    Environment target = Environment::Neutral;
    Clock::time_point started{};
    bool transitioning{};
    void Update(Environment next, Clock::time_point now) {
        if (transitioning) {
            float t = std::clamp(std::chrono::duration<float>(now - started).count() / 1.5f, 0.0f, 1.0f);
            t = t * t * (3 - 2 * t);
            for (size_t i = 0; i < current.size(); ++i) current[i] = BlendPageColor(from[i], to[i], t);
            if (t >= 1) transitioning = false;
        }
        if (next != target) {
            target = next; from = current; to = EnvironmentalPalettes[static_cast<unsigned>(next)];
            started = now; transitioning = true;
        }
    }
    std::string Key() const {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "module:eevee-environment:%06x,%06x,%06x", current[0], current[1], current[2]);
        return buf;
    }
};
inline constexpr std::string_view EnvironmentPrefix = "module:eevee-environment:";
inline acnh::Image EnvironmentImage(std::string_view key) {
    unsigned a{}, b{}, c{}; char extra{};
    const std::string value(key);
    if (std::sscanf(value.c_str(), "%x,%x,%x%c", &a, &b, &c, &extra) != 3 ||
        a > 0xffffff || b > 0xffffff || c > 0xffffff) return {};
    acnh::Image image(96, 4);
    for (int x = 0; x < image.w; ++x) {
        const float t = float(x) / (image.w - 1);
        const auto color = t < .5f ? BlendPageColor(a, b, t * 2) : BlendPageColor(b, c, (t - .5f) * 2);
        for (int y = 0; y < image.h; ++y) {
            auto* p = image.At(x, y);
            for (unsigned channel = 0; channel < 3; ++channel) p[channel] = uint8_t(color >> (16 - 8 * channel));
            p[3] = 255;
        }
    }
    return image;
}
} // namespace eevee
