// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "0100AA001415E000_unity.h"
#include "eevee_map_state.h"
#include "texture_blocks.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace eevee {
struct SceneArchive {
  uint64_t hash;
  std::string path;
};
inline std::vector<SceneArchive>
ReadBattleScenes(const EdenDsmodHostApi &host) {
  const auto b =
      ReadMapTable(host, "romfs:/bin/battle/data_table/beluga_background.prmb");
  std::vector<SceneArchive> result;
  if (b.empty())
    return result;
  try {
    const auto entries = dsmod_flat::Table(b).Tables(1);
    for (size_t i = 0; i < entries.size(); ++i) {
      if (entries[i].Scalar(0, 1) != 4)
        continue;
      const auto hash = entries[i].Child(1).Scalar(0, 8);
      for (size_t j = i + 1; j < entries.size() && j <= i + 4; ++j) {
        if (entries[j].Scalar(0, 1) != 3)
          continue;
        const auto child = entries[j].Child(1);
        const auto f = child.Field(0, 4);
        if (!f)
          continue;
        const auto p = child.Target(f), len = dsmod_flat::Read(b, p, 4);
        if (len > 256 || p + 4 > b.size() || len > b.size() - p - 4)
          continue;
        const std::string path(reinterpret_cast<const char *>(b.data() + p + 4),
                               len);
        constexpr std::string_view prefix = "data:/bin/archive/background/";
        if (path.starts_with(prefix) && path.ends_with(".gfpak")) {
          result.push_back({hash, "romfs:" + path.substr(5)});
          break;
        }
      }
    }
  } catch (const std::runtime_error &) {
    result.clear();
  }
  return result;
}
inline acnh::Image BattleTexture(const EdenDsmodHostApi &host,
                                 const std::string &path) {
  using dsmod_flat::Read;
  using dsmod_flat::Require;
  if (!host.read_romfs)
    return {};
  const auto n = host.read_romfs(host.userdata, path.c_str(), 0, nullptr, 0);
  if (!n || n > 8 * 1024 * 1024)
    return {};
  std::vector<uint8_t> pak(n);
  if (host.read_romfs(host.userdata, path.c_str(), 0, pak.data(), n) != n)
    return {};
  try {
    Require(n >= 40 && std::memcmp(pak.data(), "GFLXPACK", 8) == 0);
    const auto count = Read(pak, 16, 4), table = Read(pak, 24, 8);
    Require(count <= 4096 && table <= n && count * 24 <= n - table);
    std::vector<uint8_t> chosen;
    uint64_t chosen_info{};
    int best = 0;
    const auto slash = path.rfind('/'), dot = path.rfind('.');
    const auto scene =
        (slash != path.npos && dot != path.npos && dot > slash + 7)
            ? std::string("btl_") + path.substr(slash + 7, dot - slash - 7)
            : std::string{};
    for (size_t i = 0; i < count; ++i) {
      const auto p = table + i * 24, comp = Read(pak, p + 2, 2),
                 size = Read(pak, p + 4, 4), packed = Read(pak, p + 8, 4),
                 off = Read(pak, p + 16, 8);
      if (comp != 2 || size < 128 || size > 2 * 1024 * 1024 || off > n ||
          packed > n - off || packed < 5 ||
          std::memcmp(pak.data() + off, "QBNTX", 5) != 0)
        continue;
      std::vector<uint8_t> b(size);
      if (!ff6_unity::Lz4Block(pak.data() + off, packed, b.data(), b.size()) ||
          std::memcmp(b.data(), "BNTX", 4) != 0)
        continue;
      const auto num = Read(b, 0x24, 4), ptr = Read(b, 0x28, 8);
      if (num == 0 || num > 64 || ptr > b.size() || num * 8 > b.size() - ptr)
        continue;
      for (size_t j = 0; j < num; ++j) {
        const auto info = Read(b, ptr + j * 8, 8);
        if (info > b.size() || b.size() - info < 0x78 ||
            std::memcmp(b.data() + info, "BRTI", 4) != 0)
          continue;
        const auto namep = Read(b, info + 0x60, 8);
        if (namep > b.size() || b.size() - namep < 2)
          continue;
        const auto len = Read(b, namep, 2);
        if (!len || len > 128 || namep + 2 > b.size() ||
            len > b.size() - namep - 2)
          continue;
        const std::string name(
            reinterpret_cast<const char *>(b.data() + namep + 2), len);
        const auto fmt = Read(b, info + 0x1c, 4) >> 8;
        if (fmt != 0x1a && fmt != 0x1c)
          continue;
        const bool ground =
            name.starts_with("grd") || name.starts_with("floor");
        const int rank =
            ground && !scene.empty() && name.find(scene) != name.npos ? 5
            : name.starts_with("grd")                                 ? 3
            : name.starts_with("floor")                               ? 2
                                                                      : 0;
        if (rank > best) {
          chosen = b;
          chosen_info = info;
          best = rank;
        }
      }
      if (best == 5)
        break;
    }
    if (!best)
      return {};
    const auto w = Read(chosen, chosen_info + 0x24, 4),
               h = Read(chosen, chosen_info + 0x28, 4);
    const auto fmt = Read(chosen, chosen_info + 0x1c, 4) >> 8,
               bh = Read(chosen, chosen_info + 0x34, 4) & 7;
    const auto mips = Read(chosen, chosen_info + 0x70, 8);
    Require(w >= 4 && h >= 4 && w <= 4096 && h <= 4096 &&
            mips <= chosen.size() && chosen.size() - mips >= 8);
    const auto data = Read(chosen, mips, 8);
    const auto blockbytes = fmt == 0x1c ? 16u : 8u;
    const auto blocksx = (w + 3) / 4, blocksy = (h + 3) / 4,
               gobs = (blocksx * blockbytes + 63) / 64;
    acnh::Image out(96, 32);
    for (int y = 0; y < out.h; ++y)
      for (int x = 0; x < out.w; ++x) {
        const auto bx = uint64_t(x) * blocksx / out.w,
                   by = uint64_t(y) * blocksy / out.h;
        const auto at =
            data + texture_blocks::BlockLinear(bx * blockbytes, by, gobs, bh);
        Require(at <= chosen.size() && blockbytes <= chosen.size() - at);
        uint8_t block[16]{};
        if (fmt == 0x1a) {
          block[0] = block[1] = 255;
          std::memcpy(block + 8, chosen.data() + at, 8);
        } else
          std::memcpy(block, chosen.data() + at, 16);
        uint8_t pixels[64];
        texture_blocks::DecodeBc3Block(block, pixels, 16);
        unsigned sums[3]{};
        for (int p = 0; p < 16; ++p)
          for (int c = 0; c < 3; ++c)
            sums[c] += pixels[p * 4 + c];
        auto *dst = out.At(x, y);
        for (int c = 0; c < 3; ++c)
          dst[c] = uint8_t((sums[c] / 16 * 3 + 48) / 4);
        dst[3] = 255;
      }
    for (int pass = 0; pass < 4; ++pass) {
      const auto old = out.rgba;
      for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x)
          for (int c = 0; c < 3; ++c) {
            unsigned total = 0;
            int n2 = 0;
            for (int dy = -2; dy <= 2; ++dy)
              for (int dx = -2; dx <= 2; ++dx) {
                const int xx = std::clamp(x + dx, 0, out.w - 1),
                          yy = std::clamp(y + dy, 0, out.h - 1);
                total += old[(yy * out.w + xx) * 4 + c];
                ++n2;
              }
            out.At(x, y)[c] = uint8_t(total / n2);
          }
    }
    return out;
  } catch (const std::runtime_error &) {
    return {};
  }
}
} // namespace eevee
