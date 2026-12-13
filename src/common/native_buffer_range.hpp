#pragma once
#include <conduit/types.hpp>

namespace conduit::detail {
    // DX12 IA views contain a 32-bit byte count. Validate before subtracting or narrowing.
    constexpr bool valid_native_buffer_view(const buffer_desc& desc, uint64_t offset, buffer_usage usage,
                                            uint32_t alignment) noexcept {
        return alignment && offset % alignment == 0 && has(desc.usage, usage) && offset < desc.size &&
               desc.size - offset <= UINT32_MAX;
    }

    constexpr bool valid_native_indexed_range(uint32_t bytes, uint32_t element_size, uint32_t first,
                                              uint32_t count) noexcept {
        if (element_size != 2 && element_size != 4)
            return false;
        const uint32_t capacity = bytes / element_size;
        return first <= capacity && count <= capacity - first;
    }

    constexpr bool valid_dispatch_arguments(const buffer_desc& desc, uint64_t offset) noexcept {
        constexpr uint64_t bytes = 3 * sizeof(uint32_t);
        return has(desc.usage, buffer_usage::indirect) && offset % 4 == 0 && offset <= desc.size &&
               desc.size - offset >= bytes;
    }
}
