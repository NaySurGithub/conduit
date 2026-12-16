#pragma once
#include <conduit/types.hpp>
#include <algorithm>
#include <array>
#include <span>

namespace conduit::gles {
    // Filter redundant commands before the worker stream is allocated/copied. The replay
    // cache still owns actual GL state. No references to caller memory survive recording.
    class recorded_state {
        struct group_slot {
            bind_group_handle handle{};
            uint32_t count = 0;
            std::array<uint32_t, max_dynamic_offsets> offsets{};
        };
        struct stream_slot {
            buffer_handle handle{};
            uint64_t offset = 0;
        };
        std::array<group_slot, max_bind_groups> groups_{};
        std::array<stream_slot, max_vertex_streams> vertices_{};
        stream_slot index_{};
        index_type type_{};
        pipeline_handle pipeline_{};
        rect scissor_{};
        bool have_scissor_ = false;

    public:
        void reset() { *this = {}; }

        bool pipeline(pipeline_handle next) {
            if (next && pipeline_ == next)
                return false;
            pipeline_ = next;
            return true;
        }
        bool group(uint32_t set, bind_group_handle handle, std::span<const uint32_t> offsets) {
            if (set >= groups_.size())
                return true;
            auto& g = groups_[set];
            if (!handle || offsets.size() > max_dynamic_offsets) {
                g.handle = {};
                return true;
            }
            if (handle == g.handle && g.count == offsets.size() &&
                std::equal(offsets.begin(), offsets.end(), g.offsets.begin()))
                return false;
            g.handle = handle;
            g.count = static_cast<uint32_t>(offsets.size());
            std::copy(offsets.begin(), offsets.end(), g.offsets.begin());
            return true;
        }
        bool vertex(uint32_t slot, buffer_handle handle, uint64_t offset) {
            if (slot >= vertices_.size())
                return true;
            auto& v = vertices_[slot];
            if (handle && handle == v.handle && offset == v.offset)
                return false;
            v = {handle, offset};
            return true;
        }
        bool index(buffer_handle handle, index_type type, uint64_t offset) {
            if (handle && handle == index_.handle && type == type_ && offset == index_.offset)
                return false;
            index_ = {handle, offset};
            type_ = type;
            return true;
        }
        bool scissor(const rect& r) {
            if (have_scissor_ && r.x == scissor_.x && r.y == scissor_.y && r.width == scissor_.width &&
                r.height == scissor_.height)
                return false;
            have_scissor_ = true;
            scissor_ = r;
            return true;
        }
    };
}
