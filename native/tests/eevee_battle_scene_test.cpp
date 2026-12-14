// SPDX-License-Identifier: GPL-3.0-or-later
#include "eevee_battle_scene.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
struct Fake {
  std::vector<uint8_t> bg, pak;
};
size_t read_rom(void *x, const char *path, uint64_t off, void *out, size_t n) {
  auto *f = (Fake *)x;
  auto &b = std::strstr(path, ".prmb") ? f->bg : f->pak;
  if (!out)
    return b.size();
  if (off > b.size() || n > b.size() - off)
    return 0;
  std::memcpy(out, b.data() + off, n);
  return n;
}
std::vector<uint8_t> file(const char *p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
int main(int argc, char **argv) {
  if (argc != 3)
    return 1;
  Fake f{file(argv[1]), file(argv[2])};
  EdenDsmodHostApi h{};
  h.userdata = &f;
  h.read_romfs = read_rom;
  auto scenes = eevee::ReadBattleScenes(h);
  auto it = std::ranges::find(scenes, 0x1000d52a5fbf31d7ULL,
                              &eevee::SceneArchive::hash);
  if (it == scenes.end() ||
      it->path != "romfs:/bin/archive/background/btl_N_nibi.gfpak")
    return 2;
  auto image = eevee::BattleTexture(h, it->path);
  if (image.Empty() || image.w != 96 || image.h != 32)
    return 3;
  auto [lo, hi] = std::minmax_element(image.rgba.begin(), image.rgba.end());
  if (*lo == *hi)
    return 4;
  std::printf("Parsed %zu scene entries; decoded Pewter floor %dx%d\n",
              scenes.size(), image.w, image.h);
  return 0;
}
