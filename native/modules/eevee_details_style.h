// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "pla_font.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>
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
            size_t nearest_edge = 0;
            for (size_t i = 0; i < direction.size(); ++i) {
                const auto j = (i + 1) % direction.size();
                const auto project = Cross(outer[i], outer[j], point) / radius;
                inside &= project >= 0;
                if (project < distance_to_edge) {
                    nearest_edge = i;
                    distance_to_edge = project;
                }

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
                    profile_edge |= Cross(profile[i], profile[j], point) < 2.0f * length;
                }
                const auto d = direction[i];
                const float dx = point.x - center, dy = point.y - center;
                axis |= std::abs(d.x * dy - d.y * dx) < 0.8f;
            }
            if (!inside)
                continue;
            using Color = std::array<uint8_t, 4>;
            constexpr Color lime{209, 237, 79, 255}, green{42, 223, 115, 255};
            const auto color = distance_to_edge < 6.0f ? (nearest_edge % 2 ? lime : green) :
                               distance_to_edge < 8.0f ? Color{105, 123, 104, 255} :
                               profile_edge ? Color{250, 255, 234, 255} :
                               filled ? Color{170, 221, 111, 255} :
                               axis ? Color{142, 157, 137, 255} :
                               Color{216, 223, 212, 255};
            std::copy(color.begin(), color.end(), image.At(x, y));
        }
    }
    return image;
}

// Neutral rounded masks take their fill color from the Details widgets.
inline acnh::Image RoundedDetailsMask(int width, int height, float radius) {
    acnh::Image image(width, height);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f;
            const float dx = u - std::clamp(u, radius, image.w - radius);
            const float v = y + 0.5f;
            const float dy = v - std::clamp(v, radius, image.h - radius);
            auto* pixel = image.At(x, y);
            pixel[0] = pixel[1] = pixel[2] = 255;
            const auto coverage = std::clamp(radius + 0.5f - std::hypot(dx, dy), 0.0f, 1.0f);
            pixel[3] = static_cast<uint8_t>(coverage * 255);
        }
    }
    return image;
}

inline acnh::Image PartyCard() {
    auto image = RoundedDetailsMask(530, 232, 32.0f);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float dx = u - std::clamp(u, 32.0f, 498.0f);
            const float dy = v - std::clamp(v, 32.0f, 200.0f);
            const float edge = 32.0f - std::hypot(dx, dy);
            const float glow = std::clamp(1.0f - std::hypot((u - 265.0f) / 430.0f,
                                                          (v - 151.0f) / 167.0f), 0.0f, 1.0f);
            const std::array<float, 3> mint{142, 215, 165}, cream{252, 253, 226};
            const std::array<uint8_t, 3> rim{130, 208, 152}, border{248, 255, 232};
            auto* pixel = image.At(x, y);
            for (size_t c = 0; c < mint.size(); ++c) {
                pixel[c] = edge < 2.5f ? rim[c] : edge < 6.0f ? border[c] :
                    static_cast<uint8_t>(std::lerp(mint[c], cream[c], glow));
            }
        }
    }
    return image;
}

inline constexpr std::string_view PartyHpPrefix = "module:eevee-party:hp:";

inline acnh::Image PartyHpTrack(std::string_view source) {
    unsigned percent{};
    const auto [end, error] = std::from_chars(source.data(), source.data() + source.size(), percent);
    if (error != std::errc{} || end != source.data() + source.size() || percent > 100)
        return {};
    auto image = RoundedDetailsMask(224, 22, 11.0f);
    const float fill = 216.0f * percent / 100.0f;
    const float radius = std::min(7.0f, fill / 2.0f);
    using RGB = std::array<uint8_t, 3>;
    const RGB first = percent <= 20 ? RGB{219, 66, 63} : percent <= 50 ? RGB{242, 170, 45} :
                                                                           RGB{62, 190, 111};
    const RGB last = percent <= 20 ? RGB{253, 118, 91} : percent <= 50 ? RGB{255, 217, 89} :
                                                                           RGB{169, 222, 75};
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float dx = u - std::clamp(u, 11.0f, 213.0f);
            auto* pixel = image.At(x, y);
            const RGB track = std::hypot(dx, v - 11.0f) >= 8.0f
                ? RGB{50, 151, 173} : RGB{49, 89, 85};
            std::copy(track.begin(), track.end(), pixel);
            const float fx = u - std::clamp(u, 4.0f + radius, 4.0f + fill - radius);
            const float fy = v - std::clamp(v, 4.0f + radius, 18.0f - radius);
            if (percent && std::hypot(fx, fy) <= radius) {
                for (size_t c = 0; c < first.size(); ++c)
                    pixel[c] = static_cast<uint8_t>(std::lerp(float(first[c]), float(last[c]), u / 224.0f));
            }
        }
    }
    return image;
}

inline constexpr std::string_view DetailsPanelPrefix = "module:eevee-details:panel-";

inline acnh::Image DetailsPanel(std::string_view name) {
    if (name == "moves")
        return RoundedDetailsMask(540, 546, 24.0f);
    if (name == "stats")
        return RoundedDetailsMask(608, 546, 24.0f);
    if (name == "info")
        return RoundedDetailsMask(364, 278, 24.0f);
    return {};
}

inline acnh::Image FolderCloseIcon() {
    acnh::Image image(38, 38);
    constexpr float center = 19.0f, extent = 11.5f, radius = 2.8f;
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            // Folding the coordinates reduces both diagonals to a single rounded stroke.
            const float u = std::abs(x + 0.5f - center);
            const float v = std::abs(y + 0.5f - center);
            const float projection = std::min((u + v) * 0.5f, extent);
            const float distance = std::hypot(u - projection, v - projection);
            const float coverage = std::clamp(radius + 0.5f - distance, 0.0f, 1.0f);
            auto* pixel = image.At(x, y);
            pixel[0] = pixel[1] = pixel[2] = 255;
            pixel[3] = static_cast<uint8_t>(coverage * 255);
        }
    }
    return image;
}

inline constexpr std::string_view FolderPrefix = "module:eevee-folder:";

// Draw the page edge and front tab as one stroked path. Rear tabs use the same
// contour without the horizontal page edge, which is drawn in front of them.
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
    constexpr int page_width = 1240;
    const auto [width, height, fill, border, anchor] = style;
    if (width < 100 || width > 240 || height < 70 || height > 120 ||
        fill > 0xffffff || border > 0xffffff ||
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

inline std::array<uint8_t, 3> MoveTypeColor(unsigned type) {

    // The body uses a light version of each move type's hue. The chevron stays dark
    // enough to keep white PP values readable on light and saturated types.
    constexpr std::array<std::array<uint8_t, 3>, 18> fill{{
        {217, 224, 225}, {238, 181, 171}, {194, 207, 242}, {222, 186, 233},
        {235, 207, 161}, {224, 208, 164}, {218, 229, 155}, {201, 189, 228},
        {198, 213, 222}, {248, 189, 150}, {177, 218, 246}, {198, 233, 158},
        {250, 232, 154}, {250, 185, 207}, {187, 231, 237}, {194, 189, 240},
        {199, 189, 187}, {247, 201, 222},
    }};
    return fill[std::min(type, 17u)];
}

using MoveColor = std::array<uint8_t, 3>;

struct MoveRowPalette {
    MoveColor rim, border, arrow, bevel, light, shadow;
};

inline MoveRowPalette MoveColors(unsigned type) {
    const auto fill = MoveTypeColor(type);
    const auto mix = [&](MoveColor target, float weight) {
        MoveColor result{};
        for (size_t channel = 0; channel < result.size(); ++channel)
            result[channel] = static_cast<uint8_t>(std::lerp(float(fill[channel]),
                                                            float(target[channel]), weight));
        return result;
    };
    return {
        mix({49, 55, 56}, 0.64f),
        mix({255, 255, 252}, 0.68f),
        mix({26, 29, 32}, 0.84f),
        mix({74, 89, 92}, 0.46f),
        mix({255, 255, 255}, 0.17f),
        mix({92, 110, 113}, 0.09f),
    };
}

inline float MoveBoxDistance(float x, float y, float left, float top, float right,
                             float bottom, float radius) {
    const float dx = std::abs(x - (left + right) / 2) - (right - left) / 2 + radius;
    const float dy = std::abs(y - (top + bottom) / 2) - (bottom - top) / 2 + radius;
    return radius - std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) -
           std::min(std::max(dx, dy), 0.0f);
}

inline constexpr std::string_view MoveInfoPrefix = "module:eevee-move-info:";

inline acnh::Image MoveInfoPanel(std::string_view source) {
    const auto separator = source.find(',');
    if (separator == source.npos)
        return {};
    unsigned type{}, row{};
    const auto middle = source.data() + separator;
    const auto end = source.data() + source.size();
    const auto [type_end, type_error] = std::from_chars(source.data(), middle, type);
    const auto [row_end, row_error] = std::from_chars(middle + 1, end, row);
    if (type_error != std::errc{} || type_end != middle || row_error != std::errc{} ||
        row_end != end || type >= 18 || row >= 4)
        return {};

    constexpr int width = 1152, height = 546;
    constexpr float panel_left = 544.0f, join_radius = 18.0f;
    const float row_top = 25.0f + row * 130.0f;
    const float row_center = row_top + 51.0f;
    const auto palette = MoveColors(type);
    acnh::Image image(width, height);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float row_edge = MoveBoxDistance(u, v, 0.0f, row_top, panel_left + 28.0f,
                                                   row_top + 102.0f, 13.0f);
            const float panel_edge = MoveBoxDistance(u, v, panel_left, 0.0f, width, height, 24.0f);
            // Smooth the concave joins without changing the straight top and bottom of the row.
            const float blend = std::max(join_radius - std::abs(row_edge - panel_edge), 0.0f);
            const float edge = std::max(row_edge, panel_edge) + blend * blend / (4.0f * join_radius);
            if (edge <= -0.5f)
                continue;

            MoveColor color;
            const float pp_bevel = std::abs(v - row_center) * (58.0f / 102.0f) * 0.78f;
            // The label is centered at canvas x=491, or x=437 inside this image.
            const float pp_distance = std::abs(u - 437.0f) + pp_bevel;
            if (edge < 2.5f)
                color = palette.rim;
            else if (edge < 5.0f)
                color = palette.border;
            else if (pp_distance <= 91.0f)
                color = palette.arrow;
            else if (pp_distance <= 110.0f)
                color = palette.bevel;
            else
                color = v < row_center ? palette.light : palette.shadow;

            auto* pixel = image.At(x, y);
            std::copy(color.begin(), color.end(), pixel);
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline acnh::Image MoveCategoryIcon(unsigned category) {
    acnh::Image image(44, 44);
    using RGB = std::array<uint8_t, 3>;
    constexpr std::array<RGB, 3> colors{{{84, 104, 111}, {167, 66, 45}, {59, 84, 150}}};
    if (category >= colors.size())
        return {};
    const auto color = colors[category];
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f - 22.0f, v = y + 0.5f - 22.0f;
            const float radius = std::hypot(u, v);
            const float angle = std::atan2(v, u);
            float edge;
            if (category == 1)
                edge = 13.0f + 6.0f * std::cos(angle * 8) - radius;
            else if (category == 2)
                edge = std::max(2.2f - std::abs(radius - 8.0f), 2.4f - std::abs(radius - 16.0f));
            else
                edge = std::max({4.0f - std::hypot(u + 13.0f, v), 4.0f - radius,
                                 4.0f - std::hypot(u - 13.0f, v)});
            auto* pixel = image.At(x, y);
            std::copy(color.begin(), color.end(), pixel);
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline constexpr std::string_view MoveRowPrefix = "module:eevee-details:move-row:";

inline acnh::Image DetailsMoveRow(std::string_view source) {
    unsigned type{};
    const auto [end, error] = std::from_chars(source.data(), source.data() + source.size(), type);
    if (error != std::errc{} || end != source.data() + source.size())
        return {};
    if (type >= 18)
        return {};
    const auto palette = MoveColors(type);
    acnh::Image image(500, 58);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float dx = u - std::clamp(u, 10.0f, 490.0f);
            const float dy = v - std::clamp(v, 10.0f, 48.0f);
            const float edge = 10.0f - std::hypot(dx, dy);
            const float bevel = std::abs(v - 29.0f) * 0.78f;
            MoveColor color;
            if (edge < 2.5f)
                color = palette.rim;
            else if (edge < 5.0f)
                color = palette.border;
            else if (u >= 380.0f + bevel)
                color = palette.arrow;
            else if (u >= 353.0f + bevel)
                color = palette.bevel;
            else
                color = y < 29 ? palette.light : palette.shadow;
            auto* pixel = image.At(x, y);
            std::copy(color.begin(), color.end(), pixel);
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline acnh::Image DetailsBackground(bool party = false) {
    acnh::Image image(310, 238);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x / 309.0f, v = y / 237.0f;
            const float glow = std::max(0.0f, 1 - std::hypot(u - 0.24f, v - 0.56f) * 1.35f);
            const float band = ((x + 2 * y) / 92) % 2 ? 0.04f : 0.0f;
            const auto value = glow * 0.68f + band;
            auto* pixel = image.At(x, y);
            const float fade = party ? std::clamp((1.0f - v) * 5.0f, 0.0f, 1.0f) : 1.0f;
            constexpr std::array<float, 3> party_base{46, 73, 64}, details_base{86, 118, 102};
            constexpr std::array<float, 3> light{144, 119, 123};
            const auto& base = party ? party_base : details_base;
            constexpr std::array<float, 3> details_tab{40, 69, 54};
            const float t = std::clamp((v - 0.78f) / 0.22f, 0.0f, 1.0f);
            const float footer_blend = t * t * (3.0f - 2.0f * t);
            for (size_t c = 0; c < base.size(); ++c)
                pixel[c] = static_cast<uint8_t>(party
                    ? base[c] + value * fade * light[c]
                    : std::lerp(base[c] + value * light[c], details_tab[c], footer_blend));
            pixel[3] = 255;
        }
    }
    return image;
}
} // namespace eevee
