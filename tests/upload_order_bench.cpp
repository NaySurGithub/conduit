#include "common/upload_order.hpp"
#include <chrono>
#include <cstdio>
#include <random>
using namespace conduit;
int main() {
    std::mt19937 rng(187);
    for (unsigned n : {1, 127, 128, 129, 511, 512, 4096, 32768}) {
        std::vector<buffer_upload> batch(n);
        std::vector<size_t> a, b;
        std::vector<double> times[2];
        for (unsigned frame = 0; frame < 110; ++frame) {
            for (auto& c : batch) {
                c.dst.value = (rng() % 24) + 1;
                c.dst_offset = uint64_t(rng() % 65536) * 256;
                if (frame < 10)
                    c.dst_offset |= uint64_t(rng()) << 32;
                if (frame == 0) {
                    c.dst.value = 1;
                    c.dst_offset &= uint64_t{1} << 63;
                }
                if (frame == 1) {
                    c.dst.value = rng() | 1u;
                    c.dst_offset = 0;
                }
                if (frame == 2) {
                    c.dst.value = 0x80000000u | (rng() & 31u);
                    c.dst_offset = uint64_t(rng()) << 48;
                }
            }
            auto less = [&](size_t i, size_t j) {
                auto& x = batch[i];
                auto& y = batch[j];
                return x.dst.value < y.dst.value || (x.dst == y.dst && x.dst_offset < y.dst_offset);
            };
            for (unsigned i = 0; i < 2; ++i) {
                auto start = std::chrono::steady_clock::now();
                unsigned k = (frame + i) % 2;
                if (k)
                    detail::upload_order(batch, b);
                else {
                    a.resize(n);
                    std::iota(a.begin(), a.end(), size_t(0));
                    std::sort(a.begin(), a.end(), less);
                }
                if (frame >= 10)
                    times[k].push_back(
                        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
            }
            std::vector<bool> seen(n);
            for (unsigned i = 0; i < n; ++i) {
                if (b[i] >= n || seen[b[i]] || less(a[i], b[i]) || less(b[i], a[i]))
                    return 1;
                seen[b[i]] = true;
            }
        }
        for (auto& t : times) {
            std::sort(t.begin(), t.end());
            std::printf("%u %s median %.3f us p99 %.3f us\n", n, &t == times ? "baseline" : "candidate", t[49], t[98]);
        }
    }
}
