// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "acnh_types.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <numbers>
#include <optional>
#include <string_view>
#include <vector>

namespace eevee {
struct PageTheme {
    uint32_t fill, border;
};

inline uint32_t BlendPageColor(uint32_t from, uint32_t to, float weight) {
    uint32_t result{};
    for (const unsigned shift : {0u, 8u, 16u}) {
        const float a = (from >> shift) & 0xff;
        const float b = (to >> shift) & 0xff;
        result |= static_cast<uint32_t>(std::lround(std::lerp(a, b, weight))) << shift;
    }
    return result;
}

inline std::optional<PageTheme> ResolvePageTheme(std::string_view key) {
    struct Entry {
        std::string_view name;
        PageTheme theme;
    };
    constexpr Entry themes[]{
        {"battle", {0x4D306D, 0xB193D6}},
        {"battle_fight", {0x713344, 0xD995A5}},
        {"battle_pokemon", {0x2E4940, 0x77A994}},
        {"battle_item", {0x594224, 0xB79A60}},
        {"party", {0x2E4940, 0x77A994}}, {"box", {0x31445E, 0x759AC0}},
        {"pokedex", {0x59333B, 0xC5808A}}, {"bag", {0x4E3D24, 0xB79A60}},
        {"map", {0x473025, 0x9D7456}}, {"trainer", {0x443654, 0x9E85BC}},
    };
    constexpr std::string_view subpage = ".light";
    const bool lighter = key.ends_with(subpage);
    if (lighter)
        key.remove_suffix(subpage.size());
    for (const auto& entry : themes) {
        if (entry.name == key) {
            if (!lighter)
                return entry.theme;
            if (key == "bag" || key == "battle_item")
                return PageTheme{0x886931, 0xE6C76D};
            return PageTheme{BlendPageColor(entry.theme.fill, 0xF0F5E9, 0.19f),
                             BlendPageColor(entry.theme.border, 0xF0F5E9, 0.21f)};
        }
    }
    return std::nullopt;
}

inline bool ReadPageDimension(std::string_view field, unsigned& result) {
    const auto [end, error] = std::from_chars(field.data(), field.data() + field.size(), result);
    return error == std::errc{} && end == field.data() + field.size();
}

inline constexpr std::string_view PageBackgroundPrefix = "module:eevee-page:";

inline acnh::Image PageBackground(std::string_view key) {
    const auto theme = ResolvePageTheme(key);
    if (!theme)
        return {};
    acnh::Image image(310, 238);
    const auto highlight = BlendPageColor(theme->fill, 0xEAF3DF, 0.78f);
    for (int y = 0; y < image.h; ++y) {
        const float v = float(y) / (image.h - 1);
        const float t = std::clamp((v - 0.78f) / 0.22f, 0.0f, 1.0f);
        const float fade = 1.0f - t * t * (3.0f - 2.0f * t);
        for (int x = 0; x < image.w; ++x) {
            const float u = float(x) / (image.w - 1);
            const float glow = std::max(0.0f, 1.0f - std::hypot(u - 0.24f, v - 0.56f) * 1.35f);
            const float band = ((x + 2 * y) / 92) % 2 ? 0.04f : 0.0f;
            const auto color = BlendPageColor(theme->fill, highlight, (glow * 0.61f + band) * fade);
            auto* pixel = image.At(x, y);
            for (unsigned c = 0; c < 3; ++c)
                pixel[c] = static_cast<uint8_t>(color >> (16 - 8 * c));
            pixel[3] = 255;
        }
    }
    return image;
}

inline constexpr std::string_view FolderPrefix = "module:eevee-folder:";

// Draw the page edge and front tab as one stroked path. Rear tabs use the same
// contour without the horizontal page edge, which is drawn in front of them.
inline acnh::Image FolderTab(std::string_view source) {
    std::array<std::string_view, 4> fields{};
    for (size_t i = 0; i < fields.size(); ++i) {
        const auto comma = source.find(',');
        if ((comma == source.npos) != (i + 1 == fields.size()))
            return {};
        fields[i] = source.substr(0, comma);
        if (comma != source.npos)
            source.remove_prefix(comma + 1);
    }
    const auto theme = ResolvePageTheme(fields[2]);
    unsigned width{}, height{}, anchor{};
    if (!theme || !ReadPageDimension(fields[0], width) || !ReadPageDimension(fields[1], height) ||
        !ReadPageDimension(fields[3], anchor))
        return {};
    const auto [fill, border] = *theme;
    constexpr unsigned page_width = 1240;
    if (width < 100 || width > 240 || height < 70 || height > 120 ||
        (anchor && (anchor > page_width || anchor - 1 + width > page_width)))
        return {};

    struct Point {
        float x, y;
    };
    constexpr float seam = 2.0f, stroke_radius = 1.5f, shoulder = 34.0f;
    constexpr float neck = 32.0f, corner = 19.0f;
    const float left = anchor ? anchor - 1.0f : 0.0f;
    const float right = left + width;
    const float foot = height - 2.0f;
    const auto cubic = [](Point a, Point b, Point c, Point d, float t) {
        const float r = 1.0f - t;
        return Point{r*r*r*a.x + 3*r*r*t*b.x + 3*r*t*t*c.x + t*t*t*d.x,
                     r*r*r*a.y + 3*r*r*t*b.y + 3*r*t*t*c.y + t*t*t*d.y};
    };

    std::vector<Point> side;
    for (int i = 0; i <= 20; ++i)
        side.push_back(cubic({left, seam}, {left + 27, seam}, {left + neck, 21},
                             {left + neck, shoulder}, i / 20.0f));
    side.push_back({left + neck, foot - corner});
    for (int i = 1; i <= 12; ++i) {
        const float angle = i * (std::numbers::pi_v<float> / 24.0f);
        side.push_back({left + neck + corner * (1 - std::cos(angle)),
                        foot - corner + corner * std::sin(angle)});
    }
    std::vector<Point> path = side;
    if (anchor)
        path.insert(path.begin(), {0.0f, seam});
    for (auto it = side.rbegin(); it != side.rend(); ++it)
        path.push_back({left + right - it->x, it->y});
    if (anchor)
        path.push_back({float(page_width), seam});

    acnh::Image image(anchor ? page_width : width, height);
    for (int y = 0; y < image.h; ++y) {
        const float v = y + 0.5f;
        float inset = right;
        if (v >= seam && v < foot) {
            for (size_t i = 1; i < side.size(); ++i) {
                const auto a = side[i - 1], b = side[i];
                if (v < b.y) {
                    inset = std::lerp(a.x, b.x, (v - a.y) / (b.y - a.y));
                    break;
                }
            }
        }
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f;
            const bool inside = (anchor && v < seam) || (u >= inset && u <= left + right - inset);
            float distance = stroke_radius + 0.5f;
            for (size_t i = 1; i < path.size(); ++i) {
                const auto a = path[i - 1], b = path[i];
                if ((!anchor && v < seam) ||
                    u < std::min(a.x, b.x) - distance || u > std::max(a.x, b.x) + distance ||
                    v < std::min(a.y, b.y) - distance || v > std::max(a.y, b.y) + distance)
                    continue;
                const float dx = b.x - a.x, dy = b.y - a.y;
                const float length_squared = dx * dx + dy * dy;
                if (length_squared == 0)
                    continue;
                const float t = std::clamp(((u - a.x) * dx + (v - a.y) * dy) /
                                           length_squared, 0.0f, 1.0f);
                distance = std::min(distance, std::hypot(u - a.x - t * dx, v - a.y - t * dy));
            }
            const float coverage = std::clamp(stroke_radius + 0.5f - distance, 0.0f, 1.0f);
            if (!inside && coverage == 0)
                continue;
            auto* pixel = image.At(x, y);
            for (int channel = 0; channel < 3; ++channel) {
                const auto shift = 16 - 8 * channel;
                const float base = (fill >> shift) & 0xff;
                const float edge = (border >> shift) & 0xff;
                pixel[channel] = static_cast<uint8_t>(inside ? std::lerp(base, edge, coverage) : edge);
            }
            pixel[3] = static_cast<uint8_t>(inside ? 255.0f : coverage * 255);
        }
    }
    return image;
}

} // namespace eevee
