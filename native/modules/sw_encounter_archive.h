// SPDX-FileCopyrightText: Copyright 2026 igawa6
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Bounds-checked GFLXPACK and FlatBuffers access for the player's encounter archives.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <vector>
#include "flatbuffer_table.h"
#include "lz4.h"
#include "core/mods/dsmod_module_abi.h"

namespace sw_archive {
using dsmod_flat::Bytes;
using dsmod_flat::Read;
using dsmod_flat::Require;
using dsmod_flat::Table;
inline std::uint64_t Hash(std::string_view s) {
    std::uint64_t h = 0xCBF29CE484222645ull;
    for (unsigned char c : s) h = (h ^ c) * 0x100000001B3ull;
    return h;
}
inline Bytes Load(const EdenDsmodHostApi& host, const char* path) {
    Require(host.read_romfs);
    const auto n = host.read_romfs(host.userdata, path, 0, nullptr, 0);
    Require(n && n <= 32 * 1024 * 1024);
    Bytes b(n);
    Require(host.read_romfs(host.userdata, path, 0, b.data(), n) == n);
    return b;
}
struct Pak {
    Bytes b;
    std::size_t files, folders, ft;
    explicit Pak(Bytes data) : b(std::move(data)) {
        Require(b.size() >= 40 && std::memcmp(b.data(), "GFLXPACK", 8) == 0);
        files = Read(b, 16, 4); folders = Read(b, 20, 4); ft = Read(b, 24, 8);
        Require(files <= 16384 && folders <= 4096);
        Require(ft <= b.size() && files * 24 <= b.size() - ft);
        Require(folders * 8 <= b.size() - 40);
    }
    Bytes Member(std::size_t i) const {
        Require(i < files);
        auto p = ft + i * 24;
        auto comp = Read(b, p+2, 2), n = Read(b, p+4, 4), c = Read(b, p+8, 4), off = Read(b, p+16, 8);
        Require(n && n <= 16 * 1024 * 1024 && off <= b.size() && c <= b.size() - off);
        if (comp == 0) { Require(n == c); return Bytes(b.begin()+off, b.begin()+off+c); }
        Require(comp == 2);
        Bytes out(n);
        Require(LZ4_decompress_safe(reinterpret_cast<const char*>(b.data()+off),
                                  reinterpret_cast<char*>(out.data()), int(c), int(n)) == int(n));
        return out;
    }
    Bytes Named(std::string_view name) const {
        for (std::size_t i=0; i<folders; ++i) {
            auto p = Read(b, 40+i*8, 8);
            Require(p <= b.size() && 16 <= b.size()-p);
            auto n = Read(b, p+8, 4);
            Require(n <= files && n*16 <= b.size()-p-16);
            for (std::size_t j=0; j<n; ++j)
                if (Read(b, p+16+j*16, 8) == Hash(name)) return Member(Read(b, p+24+j*16, 4));
        }
        throw std::runtime_error("encounter member absent");
    }
};
} // namespace sw_archive
