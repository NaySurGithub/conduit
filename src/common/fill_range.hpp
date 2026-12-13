#pragma once
#include <cstdint>
#include <optional>

namespace conduit::detail {
    // Both whole-range spellings fill complete uint32_t words to the end.
    // Reject explicit out-of-bounds or unaligned ranges before any arithmetic
    // or native command recording. An empty resolved range is a no-op.
    constexpr std::optional<uint64_t> fill_range(uint64_t capacity, uint64_t offset, uint64_t size) noexcept {
        if (offset > capacity || offset % 4)
            return std::nullopt;
        const uint64_t remaining = capacity - offset;
        if (!size || size == UINT64_MAX)
            return remaining & ~uint64_t{3};
        if (size > remaining || size % 4)
            return std::nullopt;
        return size;
    }
}
