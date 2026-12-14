// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "eevee_battle_scene.h"
#include <charconv>
#include <mutex>
#include <unordered_map>

namespace eevee {
inline constexpr std::string_view SceneImagePrefix = "module:eevee-scene:";
struct SceneAnimation {
  using Clock = std::chrono::steady_clock;
  std::mutex mutex;
  std::vector<SceneArchive> scenes;
  std::unordered_map<uint64_t, acnh::Image> cache;
  acnh::Image from, displayed, fallback;
  uint64_t target{}, epoch{};
  int rendered_step{-1};
  Clock::time_point started{}, next_load{};
  bool active{}, loaded{};

  static acnh::Image Fallback(const Palette &colors) {
    acnh::Image image(96, 32);
    for (int y = 0; y < image.h; ++y)
      for (int x = 0; x < image.w; ++x) {
        const float t = float(x) / (image.w - 1);
        const auto color =
            t < .5f ? BlendPageColor(colors[0], colors[1], t * 2)
                    : BlendPageColor(colors[1], colors[2], (t - .5f) * 2);
        auto *p = image.At(x, y);
        for (int c = 0; c < 3; ++c)
          p[c] = uint8_t(color >> (16 - 8 * c));
        p[3] = 255;
      }
    return image;
  }
  std::string Update(const EdenDsmodHostApi &host, uint64_t next,
                     const Palette &colors, Clock::time_point now) {
    if (!loaded && next && now >= next_load) {
      auto parsed = ReadBattleScenes(host);
      std::lock_guard lock(mutex);
      scenes = std::move(parsed);
      loaded = !scenes.empty();
      next_load = now + std::chrono::seconds(5);
    }
    std::lock_guard lock(mutex);
    if (next &&
        std::ranges::find(scenes, next, &SceneArchive::hash) == scenes.end())
      next = 0;
    if (next != target) {
      from = displayed.Empty() ? Fallback(colors) : displayed;
      fallback = Fallback(colors);
      target = next;
      started = now;
      ++epoch;
      rendered_step = -1;
      active = true;
    }
    if (active && !target && rendered_step >= 15) {
      active = false;
      displayed = {};
    }
    if (!active)
      return {};
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - started)
            .count();
    const int step = std::clamp<int>(int(elapsed / 100), 0, 15);
    char key[80];
    std::snprintf(key, sizeof(key), "module:eevee-scene:%llu,%d",
                  (unsigned long long)epoch, step);
    return key;
  }
  acnh::Image Render(const EdenDsmodHostApi &host, std::string_view key) {
    unsigned long long request{};
    int step{};
    char extra{};
    const std::string text(key);
    if (std::sscanf(text.c_str(), "%llu,%d%c", &request, &step, &extra) != 2 ||
        step < 0 || step > 15)
      return {};
    uint64_t id{};
    std::string path;
    acnh::Image target_image, start;
    {
      std::lock_guard lock(mutex);
      if (request != epoch || step < rendered_step)
        return {};
      id = target;
      start = from;
      if (!id)
        target_image = fallback;
      else if (const auto it = cache.find(id); it != cache.end())
        target_image = it->second;
      else {
        const auto found = std::ranges::find(scenes, id, &SceneArchive::hash);
        if (found == scenes.end())
          return {};
        path = found->path;
      }
    }
    if (!path.empty()) {
      auto image = BattleTexture(host, path);
      std::lock_guard lock(mutex);
      if (request != epoch || step < rendered_step)
        return {};
      if (image.Empty())
        image = fallback;
      cache[id] = image;
      target_image = std::move(image);
    }
    if (start.Empty() || target_image.Empty() ||
        start.rgba.size() != target_image.rgba.size())
      return {};
    {
      std::lock_guard lock(mutex);
      if (request != epoch || step < rendered_step)
        return {};
      if (rendered_step < 0) {
        started = Clock::now();
        step = 0;
      }
    }
    acnh::Image out = start;
    for (size_t i = 0; i < out.rgba.size(); i += 4)
      for (int c = 0; c < 3; ++c)
        out.rgba[i + c] =
            uint8_t((unsigned(start.rgba[i + c]) * (15 - step) +
                     unsigned(target_image.rgba[i + c]) * step + 7) /
                    15);
    {
      std::lock_guard lock(mutex);
      if (request != epoch || step < rendered_step)
        return {};
      rendered_step = step;
      displayed = out;
    }
    return out;
  }
};
} // namespace eevee
