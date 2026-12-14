#include "eevee_ground_probe.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
struct Fake {
  std::vector<unsigned char> table;
  std::map<uint64_t, uint64_t> mem;
  std::vector<std::string> logs;
};
static size_t rom(void *p, const char *, uint64_t off, void *out, size_t n) {
  auto &b = ((Fake *)p)->table;
  if (!out)
    return b.size();
  if (off > b.size() || n > b.size() - off)
    return 0;
  std::memcpy(out, b.data() + off, n);
  return n;
}
static EdenDsmodBool readmem(void *p, uint64_t a, void *out, size_t n) {
  auto &m = ((Fake *)p)->mem;
  auto it = m.find(a);
  if (it == m.end() || n > 8)
    return false;
  std::memcpy(out, &it->second, n);
  return true;
}
static void logmsg(void *p, uint32_t, const char *s) {
  ((Fake *)p)->logs.emplace_back(s);
}
int main(int argc, char **argv) {
  if (argc != 2)
    return 1;
  Fake f;
  std::ifstream in(argv[1], std::ios::binary);
  f.table.assign(std::istreambuf_iterator<char>(in), {});
  EdenDsmodHostApi h{};
  h.userdata = &f;
  h.read_romfs = rom;
  h.read_memory = readmem;
  h.log = logmsg;
  eevee::GroundProbe probe;
  probe.Load(h);
  if (probe.materials.size() != 50)
    return 2;
  auto m = std::ranges::find(probe.materials, std::string("col_gym02"),
                             &eevee::GroundProbe::Material::name);
  if (m == probe.materials.end() || m->background != 0x1000d52a5fbf31d7ULL)
    return 3;
  const uint64_t player = 0x10000, manager = 0x20000, entries = 0x30000,
                 actor = 0x40000;
  f.mem[player + 0x90] = manager;
  f.mem[manager + 0x130] = entries;
  f.mem[manager + 0x138] = 1;
  f.mem[entries] = actor;
  f.mem[actor + 0x2e0] = m->ground;
  f.mem[actor + 0xb20] = 0;
  probe.Sample(h, player, eevee::MapClock::now());
  if (f.logs.size() != 2 ||
      f.logs.back().find("col_gym02/1000d52a5fbf31d7") == std::string::npos)
    return 4;
  if (probe.selected_background != m->background)
    return 5;
  auto grass = std::ranges::find(probe.materials, std::string("col_grass"),
                                 &eevee::GroundProbe::Material::name);
  if (grass == probe.materials.end())
    return 6;
  const uint64_t actor2 = 0x50000;
  f.mem[manager + 0x138] = 2;
  f.mem[entries + 8] = actor2;
  f.mem[actor2 + 0x2e0] = grass->ground;
  f.mem[actor2 + 0xb20] = 0;
  probe.Sample(h, player, eevee::MapClock::now() + std::chrono::seconds(3));
  if (probe.selected_background != m->background)
    return 7;
  f.mem[actor + 0x2e0] = grass->ground;
  probe.Sample(h, player, eevee::MapClock::now() + std::chrono::seconds(6));
  if (probe.selected_background != grass->background)
    return 8;
  f.mem[manager + 0x138] = 1;
  f.mem.erase(actor + 0x2e0);
  probe.Sample(h, player, eevee::MapClock::now() + std::chrono::seconds(9));
  if (probe.selected_background != grass->background)
    return 9;
  probe.Sample(h, player, eevee::MapClock::now() + std::chrono::seconds(12));
  if (probe.selected_background != grass->background)
    return 10;
  probe.Sample(h, player, eevee::MapClock::now() + std::chrono::seconds(15));
  if (probe.selected_background != 0)
    return 11;
  puts("Ground probe: actor priority and temporary gaps passed");
}
