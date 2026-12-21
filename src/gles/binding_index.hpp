#pragma once
#include <conduit/types.hpp>
#include <algorithm>
#include <span>
#include <vector>

namespace conduit::gles {
    // Dense texture/sampler groups already have the desired index. Other layouts
    // retain GL's last-entry-wins semantics, including nonzero array indices.
    class binding_index {
    public:
        void assign(std::span<const bind_group_entry> entries) {
            indices_.clear();
            size_t i = 0;
            while (i < entries.size() && entries[i].binding == i)
                ++i;
            dense_ = i == entries.size();
            if (dense_)
                return;
            size_t count = i;
            for (const auto& entry : entries.subspan(i)) {
                // Outlying binding numbers should not dictate allocation size.
                if (entry.binding >= 4096)
                    return;
                count = std::max(count, static_cast<size_t>(entry.binding) + 1);
            }
            indices_.assign(count, -1);
            for (size_t j = 0; j < entries.size(); ++j)
                indices_[entries[j].binding] = static_cast<int32_t>(j);
        }

        const bind_group_entry* find(std::span<const bind_group_entry> entries, uint32_t binding) const {
            if (dense_)
                return binding < entries.size() ? &entries[binding] : nullptr;
            if (indices_.empty()) {
                const auto it = std::find_if(entries.rbegin(), entries.rend(),
                                             [binding](const auto& entry) { return entry.binding == binding; });
                return it == entries.rend() ? nullptr : &*it;
            }
            if (binding >= indices_.size() || indices_[binding] < 0)
                return nullptr;
            return &entries[static_cast<size_t>(indices_[binding])];
        }

    private:
        std::vector<int32_t> indices_;
        bool dense_ = false;
    };
}
