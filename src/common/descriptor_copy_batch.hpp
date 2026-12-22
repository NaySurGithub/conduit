#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace conduit::detail {
    template <class Handle, std::size_t Capacity = 32> class descriptor_copy_batch {
    public:
        static_assert(Capacity > 0);
        template <class Flush> void push(uint32_t at, Handle src, Flush&& sink) {
            if (count_ && (count_ == Capacity || uint64_t{first_} + count_ != at))
                flush(sink);
            if (!count_)
                first_ = at;
            sources_[count_++] = src;
        }
        template <class Flush> void flush(Flush&& sink) {
            if (!count_)
                return;
            sink(first_, std::span<const Handle>(sources_.data(), count_));
            count_ = 0;
        }

    private:
        std::array<Handle, Capacity> sources_{};
        uint32_t first_ = 0;
        std::size_t count_ = 0;
    };
}
