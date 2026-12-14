// SPDX-FileCopyrightText: Copyright 2026 igawa6
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace dsmod_flat {
using Bytes = std::vector<std::uint8_t>;
inline void Require(bool ok) { if (!ok) throw std::runtime_error("invalid encounter archive"); }
inline std::uint64_t Read(const Bytes& b, std::size_t p, unsigned n) {
    Require(n <= 8 && p <= b.size() && n <= b.size() - p);
    std::uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= std::uint64_t(b[p+i]) << (8*i);
    return v;
}
struct Table {
    const Bytes& b;
    std::size_t p;
    explicit Table(const Bytes& bytes) : Table(bytes, Read(bytes, 0, 4)) {}
    Table(const Bytes& bytes, std::size_t pos) : b(bytes), p(pos) {
        Read(b, p, 4);
        const auto vt = Vt();
        auto n = Read(b, vt, 2), obj = Read(b, vt+2, 2);
        Require(n >= 4 && !(n&1) && vt <= b.size() && n <= b.size()-vt);
        Require(obj >= 4 && p <= b.size() && obj <= b.size()-p);
    }
    std::size_t Vt() const {
        auto delta = static_cast<std::int32_t>(Read(b, p, 4));
        auto v = static_cast<std::int64_t>(p) - delta;
        Require(v >= 0 && static_cast<std::uint64_t>(v) < b.size());
        return static_cast<std::size_t>(v);
    }
    std::size_t Field(unsigned i, unsigned width) const {
        auto vt = Vt(), n = Read(b, vt, 2);
        if (4+i*2+2 > n) return 0;
        auto off = Read(b, vt+4+i*2, 2);
        if (!off) return 0;
        auto obj = Read(b, vt+2, 2);
        Require(off >= 4 && off <= obj && width <= obj-off);
        Read(b, p+off, width);
        return p+off;
    }
    std::uint64_t Scalar(unsigned i, unsigned width) const {
        auto f = Field(i, width); return f ? Read(b, f, width) : 0;
    }
    std::size_t Target(std::size_t f) const {
        Require(f != 0);
        auto rel = Read(b, f, 4); Require(rel && rel <= b.size()-f);
        return f+rel;
    }
    Table Child(unsigned i) const { return Table(b, Target(Field(i,4))); }
    std::vector<Table> Tables(unsigned i) const {
        auto f = Field(i,4);
        if (!f) return {};
        auto v = Target(f), n = Read(b,v,4);
        Require(n <= 65536 && v+4 <= b.size() && n*4 <= b.size()-v-4);
        std::vector<Table> out;
        for (std::size_t j=0; j<n; ++j) out.emplace_back(b,Target(v+4+j*4));
        return out;
    }
};
} // namespace dsmod_flat
