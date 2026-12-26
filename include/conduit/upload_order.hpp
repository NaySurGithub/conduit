#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <vector>

namespace conduit {
    // Order lightweight references by a 32-bit destination and 64-bit byte offset.
    // Sequential is for a freshly initialized sequence of indices 0..n-1.
    // Equal keys have no defined order. Test for overlap before reordering actual copies.
    template <bool Sequential = false, class Ref, class Destination, class Offset>
    void order_uploads(std::vector<Ref>& refs, Destination destination, Offset offset) {
        const size_t n = refs.size();
        const auto less = [&](Ref a, Ref b) {
            const auto x = destination(a), y = destination(b);
            return x < y || (x == y && offset(a) < offset(b));
        };
        if (std::is_sorted(refs.begin(), refs.end(), less))
            return;
        if (n < 128 || n > (std::numeric_limits<uint32_t>::max)() || n > refs.max_size() / 2) {
            std::sort(refs.begin(), refs.end(), less);
            return;
        }

        const uint64_t base = offset(refs.front());
        const uint32_t first = destination(refs.front());
        uint64_t offsets = 0;
        uint32_t destinations = 0;
        const auto original = [&](size_t i) -> Ref {
            if constexpr (Sequential)
                return i;
            else
                return refs[i];
        };
        for (size_t i = 0; i < n; ++i) {
            const auto ref = original(i);
            offsets |= uint64_t(offset(ref)) ^ base;
            destinations |= uint32_t(destination(ref)) ^ first;
        }
        refs.resize(2 * n);
        auto* in = refs.data();
        auto* out = in + n;
        using histogram = std::array<uint32_t, 256>;
        const auto scatter = [&](histogram& next, auto digit) {
            uint32_t at = 0;
            for (auto& count : next) {
                const uint32_t length = count;
                count = at;
                at += length;
            }
            for (size_t i = 0; i < n; ++i) {
                const Ref ref = in[i];
                out[next[digit(ref)]++] = ref;
            }
            std::swap(in, out);
        };
        // Most uploads come from aligned pages with a narrow range of handles.
        // Count all three digits while references still have good locality.
        const unsigned low = std::countr_zero(offsets);
        const unsigned high = std::countr_zero(destinations);
        if (offsets && destinations && (offsets >> low) <= 65535 && (offsets >> low) > 255 &&
            (destinations >> high) <= 255) {
            histogram a{}, b{}, c{};
            const auto lo = [&](Ref ref) { return (uint64_t(offset(ref)) >> low) & 255; };
            const auto hi = [&](Ref ref) { return (uint64_t(offset(ref)) >> (low + 8)) & 255; };
            const auto dst = [&](Ref ref) { return (destination(ref) >> high) & 255; };
            for (size_t i = 0; i < n; ++i) {
                const Ref ref = original(i);
                ++a[lo(ref)];
                ++b[hi(ref)];
                ++c[dst(ref)];
            }
            scatter(a, lo);
            scatter(b, hi);
            scatter(c, dst);
        } else {
            // Stable low-to-high passes skip constant bits, including generation bits.
            const auto radix = [&](uint64_t varying, auto key) {
                while (varying) {
                    const unsigned shift = std::countr_zero(varying);
                    varying &= ~(uint64_t{255} << shift);
                    histogram next{};
                    const auto digit = [&](Ref ref) { return (uint64_t(key(ref)) >> shift) & 255; };
                    for (size_t i = 0; i < n; ++i)
                        ++next[digit(Sequential ? original(i) : in[i])];
                    scatter(next, digit);
                }
            };
            radix(offsets, offset);
            radix(destinations, destination);
        }
        if (in != refs.data())
            std::copy_n(in, n, refs.data());
        refs.resize(n);
    }
}
