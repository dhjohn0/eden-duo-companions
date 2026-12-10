// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "pla_font.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace eevee {
inline constexpr std::string_view StatsPrefix = "module:eevee-stats:";

struct ChartPoint {
    float x, y;
};

inline float Cross(ChartPoint a, ChartPoint b, ChartPoint p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

inline acnh::Image RenderStats(std::string_view stats) {
    std::array<unsigned, 6> values{};
    for (size_t i = 0; i < values.size(); ++i) {
        const auto comma = stats.find(',');
        const auto field = stats.substr(0, comma);
        if (field.empty())
            return {};
        const auto end = field.data() + field.size();
        const auto [next, error] = std::from_chars(field.data(), end, values[i]);
        if (error != std::errc{} || next != end || (comma == stats.npos) != (i + 1 == values.size()))
            return {};
        if (comma != stats.npos)
            stats.remove_prefix(comma + 1);
    }
    const unsigned largest = std::min(65535u, *std::ranges::max_element(values));
    const float maximum = std::max(100u, ((largest + 99) / 100) * 100);
    constexpr float center = 120.0f, radius = 108.0f;
    constexpr std::array<ChartPoint, 6> direction{{
        {0, -1}, {0.866f, -0.5f}, {0.866f, 0.5f}, {0, 1},
        {-0.866f, 0.5f}, {-0.866f, -0.5f},
    }};
    std::array<ChartPoint, 6> outer{}, profile{};
    for (size_t i = 0; i < direction.size(); ++i) {
        const auto d = direction[i];
        const auto distance = radius * std::min(1.0f, values[i] / maximum);
        outer[i] = {center + radius * d.x, center + radius * d.y};
        profile[i] = {center + distance * d.x, center + distance * d.y};
    }
    acnh::Image image(240, 240);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const ChartPoint point{x + 0.5f, y + 0.5f};
            bool inside = true, filled = false, profile_edge = false, axis = false;
            float distance_to_edge = radius;
            for (size_t i = 0; i < direction.size(); ++i) {
                const auto j = (i + 1) % direction.size();
                const auto project = Cross(outer[i], outer[j], point) / radius;
                inside &= project >= 0;
                distance_to_edge = std::min(distance_to_edge, project);

                // Each wedge is a triangle, so uneven stat profiles still fill correctly.
                const ChartPoint origin{center, center};
                const float window_a = Cross(origin, profile[i], point);
                const float window_b = Cross(profile[j], origin, point);
                const float area = Cross(origin, profile[i], profile[j]);
                if (area > 0 && window_a >= 0 && window_b >= 0 &&
                    Cross(profile[i], profile[j], point) >= 0) {
                    filled = true;
                    const float length = std::hypot(profile[i].x - profile[j].x,
                                                    profile[i].y - profile[j].y);
                    profile_edge |= Cross(profile[i], profile[j], point) < 1.6f * length;
                }
                const auto d = direction[i];
                const float dx = point.x - center, dy = point.y - center;
                axis |= std::abs(d.x * dy - d.y * dx) < 0.65f;
            }
            if (!inside)
                continue;
            const float grid = radius * 0.866f / 4;
            const bool ring = std::abs(distance_to_edge - grid) < 0.7f ||
                              std::abs(distance_to_edge - grid * 2) < 0.7f ||
                              std::abs(distance_to_edge - grid * 3) < 0.7f;
            using Color = std::array<uint8_t, 4>;
            const auto color = distance_to_edge < 2.6f ? Color{160, 200, 134, 255} :
                               profile_edge ? Color{225, 255, 185, 255} :
                               filled ? Color{109, 174, 112, 255} :
                               axis || ring ? Color{104, 139, 120, 255} :
                                             Color{46, 76, 64, 255};
            std::copy(color.begin(), color.end(), image.At(x, y));
        }
    }
    return image;
}

// A neutral mask tinted by the Details widgets for either type, including empty.
inline acnh::Image DetailsTypePill() {
    acnh::Image image(156, 50);
    constexpr float radius = 25.0f;
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f;
            const float dx = u - std::clamp(u, radius, image.w - radius);
            const float dy = y + 0.5f - radius;
            auto* pixel = image.At(x, y);
            pixel[0] = pixel[1] = pixel[2] = 255;
            const auto coverage = std::clamp(radius + 0.5f - std::hypot(dx, dy), 0.0f, 1.0f);
            pixel[3] = static_cast<uint8_t>(coverage * 255);
        }
    }
    return image;
}

inline constexpr std::string_view FolderPrefix = "module:eevee-folder:";

// The shoulders ease inward from the page edge, then round outward into the foot.
inline acnh::Image FolderTab(std::string_view source) {
    std::array<unsigned, 5> style{};
    for (size_t i = 0; i < style.size(); ++i) {
        const auto comma = source.find(',');
        const auto field = source.substr(0, comma);
        const auto [end, error] = std::from_chars(field.data(), field.data() + field.size(),
                                                  style[i], i == 2 || i == 3 ? 16 : 10);
        if (error != std::errc{} || end != field.data() + field.size() ||
            (comma == std::string_view::npos) != (i + 1 == style.size()))
            return {};
        if (comma != std::string_view::npos)
            source.remove_prefix(comma + 1);
    }
    const auto [width, height, fill, border, front] = style;
    if (width < 100 || width > 240 || height < 70 || height > 120 ||
        fill > 0xffffff || border > 0xffffff || front > 1)
        return {};
    acnh::Image image(width, height);
    const auto ease = [](float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    for (int y = 0; y < image.h; ++y) {
        const float v = y + 0.5f;
        const float inset = 29.0f * ease(v / 54.0f) +
                            12.0f * ease((v - (image.h - 18.0f)) / 18.0f);
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f;
            const float edge = std::min({u - inset, image.w - inset - u, image.h - v});
            if (edge <= -0.5f)
                continue;
            const bool rim = edge < 2.5f || (!front && v < 2.5f);
            const auto rgb = rim ? border : fill;
            auto* pixel = image.At(x, y);
            pixel[0] = static_cast<uint8_t>(rgb >> 16);
            pixel[1] = static_cast<uint8_t>(rgb >> 8);
            pixel[2] = static_cast<uint8_t>(rgb);
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline acnh::Image DetailsMoveRow() {
    acnh::Image image(500, 58);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float dx = u - std::clamp(u, 10.0f, 490.0f);
            const float dy = v - std::clamp(v, 10.0f, 48.0f);
            const float edge = 10.0f - std::hypot(dx, dy);
            const float bevel = std::abs(v - 29.0f) * 0.78f;
            std::array<uint8_t, 3> color;
            if (edge < 2.5f)
                color = {102, 116, 109};
            else if (edge < 5.0f)
                color = {240, 245, 235};
            else if (u >= 380.0f + bevel)
                color = {58, 70, 72};
            else if (u >= 353.0f + bevel)
                color = {154, 173, 174};
            else
                color = y < 29 ? std::array<uint8_t, 3>{223, 233, 226}
                               : std::array<uint8_t, 3>{211, 224, 219};
            auto* pixel = image.At(x, y);
            std::copy(color.begin(), color.end(), pixel);
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline acnh::Image DetailsBackground() {
    acnh::Image image(310, 238);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x / 309.0f, v = y / 237.0f;
            const float glow = std::max(0.0f, 1 - std::hypot(u - 0.24f, v - 0.56f) * 1.35f);
            const float band = ((x + 2 * y) / 92) % 2 ? 0.04f : 0.0f;
            const auto value = glow * 0.68f + band;
            auto* pixel = image.At(x, y);
            pixel[0] = uint8_t(86 + value * 144);
            pixel[1] = uint8_t(118 + value * 119);
            pixel[2] = uint8_t(102 + value * 123);
            pixel[3] = 255;
        }
    }
    return image;
}
} // namespace eevee
