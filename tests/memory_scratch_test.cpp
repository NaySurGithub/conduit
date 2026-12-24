#ifdef NDEBUG
#undef NDEBUG
#endif
#include "common/reusable_scratch.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdint>
int main() {
    conduit::detail::reusable_scratch<uint32_t, 4096> pool;
    auto first = pool.acquire(512);
    auto* address = first.data();
    for (unsigned i = 0; i < 100000; ++i) {
        auto lease = pool.acquire(512);
        assert(lease.data() == address && lease.size() == 512);
        std::fill_n(lease.data(), lease.size(), i);
        assert(lease.data()[511] == i);
    }
    auto large = pool.acquire(4096);
    assert(large.temporary && large.size() == 4096 && pool.retained_bytes() <= 4096);
    assert(pool.acquire(512).data() == address);
    std::printf("100,000 reusable scratch leases; oversized requests do not inflate cache\n");
}
