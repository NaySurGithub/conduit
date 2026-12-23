#pragma once
#include <bit>
#include <cstdint>

namespace conduit::d3d12 {
    // One immutable block per live mip chain. The device holds its view lock
    // during publication and returns the block only after GPU retirement.
    class mip_views {
    public:
        static constexpr uint32_t stride = 16;
        static constexpr uint32_t capacity = 64 * stride;
        static constexpr uint32_t invalid = UINT32_MAX;

        uint32_t acquire(uint32_t count) {
            if (!free_ || !count || count > stride)
                return invalid;
            const auto slot = static_cast<uint32_t>(std::countr_zero(free_));
            free_ &= free_ - 1;
            return slot * stride;
        }

        void release(uint32_t offset) { free_ |= uint64_t{1} << (offset / stride); }

    private:
        uint64_t free_ = UINT64_MAX;
    };
}
