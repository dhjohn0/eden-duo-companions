// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstring>
#include <eevee_scene_animation.h>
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
  eevee::SceneAnimation a;
  const auto palette = eevee::EnvironmentalPalettes[0];
  auto now = eevee::SceneAnimation::Clock::now();
  const uint64_t gym = 0x1000d52a5fbf31d7ULL;
  auto k = a.Update(h, gym, palette, now);
  auto first =
      a.Render(h, std::string_view(k).substr(eevee::SceneImagePrefix.size()));
  if (first.Empty())
    return 2;
  now = eevee::SceneAnimation::Clock::now();
  k = a.Update(h, gym, palette, now + std::chrono::milliseconds(800));
  auto mid =
      a.Render(h, std::string_view(k).substr(eevee::SceneImagePrefix.size()));
  if (mid.Empty() || mid.rgba == first.rgba)
    return 3;
  k = a.Update(h, 0, palette, now + std::chrono::milliseconds(900));
  auto restart =
      a.Render(h, std::string_view(k).substr(eevee::SceneImagePrefix.size()));
  if (restart.Empty() || restart.rgba != mid.rgba)
    return 4;
  std::puts("Scene image decode, transition and interruption passed");
  return 0;
}
