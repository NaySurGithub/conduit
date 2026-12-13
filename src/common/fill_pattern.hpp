#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>

namespace conduit::detail {
    // CPU staging is consumed synchronously by GL BufferSubData and D3D11
    // UpdateSubresource. Cache immutable words, not outstanding GPU memory.
    // A one-off large fill does not increase the retained high-water mark.
    template <size_t RetainBytes = 1u << 20> class fill_pattern_cache {
        struct pattern {
            std::unique_ptr<uint32_t[]> data;
            size_t capacity = 0, initialized = 0;
            uint32_t value = 0;
        };
        pattern zero_, other_;

    public:
        struct lease {
            std::unique_ptr<uint32_t[]> temporary;
            std::span<const uint32_t> words;
        };
        lease acquire(size_t count, uint32_t value) {
            constexpr size_t limit = RetainBytes / sizeof(uint32_t);
            if (!count)
                return {};
            if (count > limit) {
                std::unique_ptr<uint32_t[]> temp(new uint32_t[count]);
                auto* data = temp.get();
                std::fill_n(data, count, value);
                return {std::move(temp), {data, count}};
            }
            auto& p = value ? other_ : zero_;
            if (p.capacity < count) {
                p.capacity = std::min(limit, std::max(count, p.capacity * 2));
                p.data.reset(new uint32_t[p.capacity]);
                p.initialized = 0;
            }
            if (p.value != value) {
                p.initialized = 0;
                p.value = value;
            }
            if (p.initialized < count) {
                std::fill_n(p.data.get() + p.initialized, count - p.initialized, value);
                p.initialized = count;
            }
            return {{}, {p.data.get(), count}};
        }
    };
}
