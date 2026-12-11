// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "acnh_types.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

namespace eevee {
inline constexpr std::string_view PopupMenuPrefix = "module:eevee-popup:";

inline acnh::Image PopupMenuSurface(std::string_view source) {
    int body_width{}, height{}, pointer{};
    for (auto* dimension : {&body_width, &height, &pointer}) {
        const auto comma = source.find(',');
        if (comma == source.npos)
            return {};
        const char* end = source.data() + comma;
        const auto parsed = std::from_chars(source.data(), end, *dimension);
        if (parsed.ptr != end || parsed.ec != std::errc{})
            return {};
        source.remove_prefix(comma + 1);
    }
    if (body_width < 40 || body_width > 2048 || height < 40 || height > 2048 ||
        pointer < 8 || pointer > 64 || (source != "left" && source != "right"))
        return {};
    const bool points_right = source == "right";
    acnh::Image image(body_width + pointer, height);
    constexpr float radius = 20.0f, half_arrow = 16.0f;
    const float middle = height / 2.0f;
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = points_right ? image.w - x - 0.5f : x + 0.5f;
            const float v = y + 0.5f;
            const float dx = u - std::clamp(u, pointer + radius, image.w - radius);
            const float dy = v - std::clamp(v, radius, image.h - radius);
            const float body = radius - std::hypot(dx, dy);
            const float arrow = std::min(pointer + 8.0f - u,
                (u * half_arrow / pointer - std::abs(v - middle)) * 0.81f);
            const float edge = std::max(body, arrow);
            if (edge <= -0.5f)
                continue;
            auto* pixel = image.At(x, y);
            const bool border = edge < 2.5f;
            pixel[0] = border ? 100 : 255;
            pixel[1] = border ? 126 : 255;
            pixel[2] = border ? 117 : 253;
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}
} // namespace eevee
