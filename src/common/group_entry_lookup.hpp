#pragma once
#include <conduit/types.hpp>
#include <array>
#include <cstdint>
#include <span>

namespace conduit::detail {
    // Most shaders use low binding numbers. Keep the index inline, preserving
    // the first array-index-zero match used by the legacy backend scan.
    class group_entry_lookup {
    public:
        void assign(std::span<const bind_group_entry> entries) {
            indexed_ = entries.size() <= missing;
            if (!indexed_)
                return;
            index_.fill(missing);
            for (size_t i = 0; i < entries.size(); ++i) {
                const auto& e = entries[i];
                if (e.array_index == 0 && e.binding < index_.size() && index_[e.binding] == missing)
                    index_[e.binding] = static_cast<uint8_t>(i);
            }
        }
        const bind_group_entry* find(std::span<const bind_group_entry> entries, uint32_t binding) const {
            if (indexed_ && binding < index_.size()) {
                const auto i = index_[binding];
                return i == missing ? nullptr : &entries[i];
            }
            for (const auto& e : entries)
                if (e.binding == binding && e.array_index == 0)
                    return &e;
            return nullptr;
        }

    private:
        // Cover 48 texture/sampler pairs. Larger tables keep the exact scan semantics.
        static constexpr uint8_t missing = 0xff;
        std::array<uint8_t, 96> index_{};
        bool indexed_ = false;
    };
}
