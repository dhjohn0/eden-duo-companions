// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eevee_bag.h"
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
inline acnh::Image RoundedDetailsMask(int width, int height, float radius, bool round_bottom = true) {
    acnh::Image image(width, height);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f;
            const float dx = u - std::clamp(u, radius, image.w - radius);
            const float v = y + 0.5f;
            const float dy = v - std::clamp(v, radius, round_bottom ? image.h - radius : float(image.h));
            auto* pixel = image.At(x, y);
            pixel[0] = pixel[1] = pixel[2] = 255;
            const auto coverage = std::clamp(radius + 0.5f - std::hypot(dx, dy), 0.0f, 1.0f);
            pixel[3] = static_cast<uint8_t>(coverage * 255);
        }
    }
    return image;
}

inline acnh::Image PartyFollowerStar() {
    acnh::Image image(36, 36);
    // Trace ten alternating outer and inner vertices, with one point at the top.
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f - 18.0f, v = y + 0.5f - 18.0f;
            const float angle = std::atan2(u, -v);
            constexpr float step = std::numbers::pi_v<float> / 5.0f;
            const float sector = std::abs(std::remainder(angle, 2.0f * step));
            constexpr float outer = 17.0f, inner = 8.3f;
            const float edge = outer * inner * std::sin(step) /
                (inner * std::sin(step - sector) + outer * std::sin(sector)) - std::hypot(u, v);
            auto* pixel = image.At(x, y);
            pixel[0] = edge < 1.65f ? 126 : 250;
            pixel[1] = edge < 1.65f ? 88 : 200;
            pixel[2] = edge < 1.65f ? 27 : 72;
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline acnh::Image PartyCard(int width = 530, int height = 232, float radius = 32.0f, bool fainted = false) {
    auto image = RoundedDetailsMask(width, height, radius);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float dx = u - std::clamp(u, radius, width - radius);
            const float dy = v - std::clamp(v, radius, height - radius);
            const float edge = radius - std::hypot(dx, dy);
            const float glow_x = (u * (530.0f / width) - 265.0f) / 430.0f;
            const float glow_y = (v * (232.0f / height) - 151.0f) / 167.0f;
            const float glow = std::clamp(1.0f - std::hypot(glow_x, glow_y), 0.0f, 1.0f);
            const auto base = fainted ? std::array<float, 3>{219, 139, 172} : std::array<float, 3>{142, 215, 165};
            const auto light = fainted ? std::array<float, 3>{255, 228, 238} : std::array<float, 3>{252, 253, 226};
            const auto rim = fainted ? std::array<uint8_t, 3>{194, 117, 155} : std::array<uint8_t, 3>{130, 208, 152};
            const auto border = fainted ? std::array<uint8_t, 3>{255, 235, 246} : std::array<uint8_t, 3>{248, 255, 232};
            auto* pixel = image.At(x, y);
            for (size_t c = 0; c < base.size(); ++c) {
                pixel[c] = edge < 2.5f ? rim[c] : edge < 6.0f ? border[c] :
                    static_cast<uint8_t>(std::lerp(base[c], light[c], glow));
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
    if (name == "candy-result")
        return RoundedDetailsMask(1164, 442, 28.0f);
    if (name == "selector")
        return RoundedDetailsMask(1240, 428, 26.0f, false);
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

inline float JoinMoveBoxes(float first, float second) {
    // Round the concave join while preserving each box's straight edges.
    constexpr float radius = 18.0f;
    const float blend = std::max(radius - std::abs(first - second), 0.0f);
    return std::max(first, second) + blend * blend / (4.0f * radius);
}

class InfoBox {
public:
    InfoBox(unsigned type, int width, int height, int header_height, bool usable = true,
            bool empty = false, bool chevron = true, bool incoming = false)
        : palette(MoveColors(type < 18 ? type : 0)), width(width), height(height),
          header_height(header_height), usable(usable), empty(empty), chevron(chevron),
          incoming(incoming) {}

    acnh::Image Render() const {
        acnh::Image image(width, height);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const float u = x + 0.5f, v = y + 0.5f;
                const float edge = Edge(u, v);
                if (edge <= -0.5f)
                    continue;

                auto color = PixelColor(u, v, edge);
                if (!usable && !empty) {
                    for (auto& channel : color)
                        channel = static_cast<uint8_t>(std::lerp(float(channel), 128.0f, 0.26f));
                }
                auto* pixel = image.At(x, y);
                std::copy(color.begin(), color.end(), pixel);
                pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
            }
        }
        return image;
    }

protected:
    virtual float Edge(float x, float y) const {
        const float radius = height == header_height ? 10.0f : 20.0f;
        return MoveBoxDistance(x, y, 0, 0, width, height, radius);
    }

    virtual MoveColor Interior(float x, float y) const {
        if (y >= header_height)
            return int(y) < header_height + 2 ? palette.rim : palette.light;
        return HeaderColor(y, header_height / 2.0f, width - x, 120.0f, 147.0f, chevron);
    }

    MoveColor HeaderColor(float y, float center, float distance, float inner, float outer,
                          bool show_chevron = true, float bevel_scale = 0.78f) const {
        const float bevel = std::abs(y - center) * bevel_scale;
        if (show_chevron && distance + bevel <= inner)
            return palette.arrow;
        if (show_chevron && distance + bevel <= outer)
            return palette.bevel;
        return y < center ? palette.light : palette.shadow;
    }

    const MoveRowPalette palette;
    const int width, height;

private:
    MoveColor PixelColor(float x, float y, float edge) const {
        if (empty)
            return edge < 2.5f ? MoveColor{118, 100, 113} : MoveColor{73, 61, 70};
        if (incoming && edge < 7.0f)
            return edge < 2.5f ? MoveColor{255, 211, 118} : MoveColor{240, 161, 48};
        if (edge < 2.5f)
            return palette.rim;
        if (edge < 5.0f)
            return palette.border;
        return Interior(x, y);
    }

    const int header_height;
    const bool usable, empty, chevron, incoming;
};

class MoveSelectInfoBox final : public InfoBox {
public:
    MoveSelectInfoBox(unsigned type, unsigned row)
        : InfoBox(type, 1152, 546, 102), row_top(25.0f + row * 130.0f) {}

private:
    float Edge(float x, float y) const override {
        constexpr float panel_left = 544.0f;
        const float row_edge = MoveBoxDistance(x, y, 0, row_top, panel_left + 28.0f,
                                               row_top + 102.0f, 13.0f);
        const float panel_edge = MoveBoxDistance(x, y, panel_left, 0, width, height, 24.0f);
        return JoinMoveBoxes(row_edge, panel_edge);
    }

    MoveColor Interior(float x, float y) const override {
        // The PP label is centered at x=437 inside the joined image.
        return HeaderColor(y, row_top + 51.0f, std::abs(x - 437.0f), 91.0f, 110.0f,
                           true, (58.0f / 102.0f) * 0.78f);
    }

    const float row_top;
};

inline constexpr std::string_view InfoBoxPrefix = "module:eevee-info-box:";

inline acnh::Image InfoBoxImage(std::string_view source) {
    if (source == "item")
        return InfoBox(12, 1068, 582, 114).Render();
    if (source == "map")
        return InfoBox(0, 580, 912, 114).Render();
    return {};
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
    return MoveSelectInfoBox(type, row).Render();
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

inline constexpr std::string_view MoveCardPrefix = "module:eevee-details:move-card:";

inline acnh::Image RenderMoveCard(unsigned type, int width, int height, int header_height,
                                  bool usable, bool empty = false, bool bevel_end = true,
                                  bool incoming = false) {
    return InfoBox(type, width, height, header_height, usable, empty, bevel_end, incoming).Render();
}

inline constexpr std::string_view BagPocketImage = "module:eevee-bag-pocket";
inline constexpr std::string_view BagWellPrefix = "module:eevee-bag-well:";

inline acnh::Image BagPocketWell(std::string_view source) {
    unsigned row{};
    const auto [end, error] = std::from_chars(source.data(), source.data() + source.size(), row);
    if (error != std::errc{} || end != source.data() + source.size() || row >= BagPockets.size())
        return {};

    // Coordinates relative to the well image origin in eevee_widgets.py.
    constexpr int width = 1176, height = 845;
    constexpr float panel_left = 450.0f, pocket_height = 91.0f;
    const float row_top = 24.0f + row * 112.0f;
    const float center = row_top + pocket_height / 2;
    const auto palette = MoveColors(0);
    acnh::Image image(width, height);
    for (int y = 0; y < image.h; ++y) {
        for (int x = 0; x < image.w; ++x) {
            const float u = x + 0.5f, v = y + 0.5f;
            const float row_edge = MoveBoxDistance(u, v, 0, row_top, panel_left + 28,
                                                   row_top + pocket_height, 10);
            const float panel_edge = MoveBoxDistance(u, v, panel_left, 0, width, height, 24);
            const float edge = JoinMoveBoxes(row_edge, panel_edge);
            if (edge <= -0.5f)
                continue;
            const auto& color = edge < 2.5f ? palette.rim : edge < 5.0f ? palette.border
                                             : v < center ? palette.light : palette.shadow;
            auto* pixel = image.At(x, y);
            std::copy(color.begin(), color.end(), pixel);
            pixel[3] = static_cast<uint8_t>(std::clamp(edge + 0.5f, 0.0f, 1.0f) * 255);
        }
    }
    return image;
}

inline acnh::Image DetailsMoveRow(std::string_view source) {
    if (source == "shade") {
        auto image = RenderMoveCard(11, 500, 58, 58, true);
        // Store opacity in the texture so the shade covers both art and text.
        for (size_t i = 0; i < image.rgba.size(); i += 4) {
            image.rgba[i] = 19;
            image.rgba[i + 1] = 27;
            image.rgba[i + 2] = 32;
            image.rgba[i + 3] = image.rgba[i + 3] * 144 / 255;
        }
        return image;
    }
    unsigned type{};
    const auto [end, error] = std::from_chars(source.data(), source.data() + source.size(), type);
    if (error != std::errc{} || end != source.data() + source.size() || type >= 18)
        return {};
    return RenderMoveCard(type, 500, 58, 58, true);
}

inline acnh::Image FightMoveCard(std::string_view source) {
    if (source == "empty")
        return RenderMoveCard(0, 560, 368, 76, false, true);
    constexpr std::string_view incoming_prefix = "incoming:";
    const bool incoming = source.starts_with(incoming_prefix);
    if (incoming)
        source.remove_prefix(incoming_prefix.size());
    if (source.size() < 3 || source[source.size() - 2] != ',' ||
        (source.back() != '0' && source.back() != '1'))
        return {};
    unsigned type{};
    const auto separator = source.data() + source.size() - 2;
    const auto [end, error] = std::from_chars(source.data(), separator, type);
    if (error != std::errc{} || end != separator || type > 18)
        return {};
    if (incoming)
        return RenderMoveCard(type, 560, 1123, 110, true, false, true, true);
    return RenderMoveCard(type, 560, 368, 76, source.back() == '1');
}

} // namespace eevee
