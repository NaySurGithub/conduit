#pragma once
#include <conduit/types.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace conduit::detail {
    // Metal and D3D11 use the first entry at array index zero. GL uses the last
    // entry for a binding, including nonzero array indices.
    enum class binding_match { first_scalar, last };
    template <binding_match Match> class binding_table {
    public:
        void assign(std::span<const bind_group_entry> entries) {
            indexed_ = entries.size() <= missing;
            if (!indexed_)
                return;
            index_.fill(missing);
            for (size_t i = 0; i < entries.size(); ++i) {
                const auto& e = entries[i];
                if (e.binding >= index_.size())
                    continue;
                if constexpr (Match == binding_match::first_scalar) {
                    if (e.array_index != 0 || index_[e.binding] != missing)
                        continue;
                }
                index_[e.binding] = static_cast<uint8_t>(i);
            }
        }
        const bind_group_entry* find(std::span<const bind_group_entry> entries, uint32_t binding) const {
            if (indexed_ && binding < index_.size()) {
                const auto i = index_[binding];
                return i == missing ? nullptr : &entries[i];
            }
            if constexpr (Match == binding_match::last) {
                const auto it = std::find_if(entries.rbegin(), entries.rend(),
                                             [binding](const auto& entry) { return entry.binding == binding; });
                return it == entries.rend() ? nullptr : &*it;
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
    using group_entry_lookup = binding_table<binding_match::first_scalar>;
    using gl_group_entry_lookup = binding_table<binding_match::last>;
}
