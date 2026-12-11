// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "acnh_types.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace eevee {
inline constexpr std::string_view PopupMenuPrefix = "module:eevee-popup:";

struct PopupMenu {
    static constexpr int Width = 368, Height = 204, Pointer = 22;
    int x, y;
    bool points_right;

    static PopupMenu Opposite(int left, int right, int center_y, int canvas_width) {
        const bool points_right = left > canvas_width / 2;
        const int x = points_right ? left - Width - Pointer - 12 : right + 12;
        return {std::clamp(x, 0, canvas_width - Width - Pointer), center_y - Height / 2,
                points_right};
    }

    static acnh::Image Draw(bool points_right) {
        acnh::Image image(Width + Pointer, Height);
        constexpr float radius = 20.0f, half_arrow = 16.0f;
        constexpr float middle = Height / 2.0f;
        for (int y = 0; y < image.h; ++y) {
            for (int x = 0; x < image.w; ++x) {
                const float u = points_right ? image.w - x - 0.5f : x + 0.5f;
                const float v = y + 0.5f;
                const float dx = u - std::clamp(u, Pointer + radius, image.w - radius);
                const float dy = v - std::clamp(v, radius, image.h - radius);
                const float body = radius - std::hypot(dx, dy);
                const float arrow = std::min(Pointer + 8.0f - u,
                    (u * half_arrow / Pointer - std::abs(v - middle)) * 0.81f);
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
};
} // namespace eevee
