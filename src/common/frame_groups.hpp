#pragma once
#include "common/handle_pool.hpp"

#include <atomic>
#include <cstdint>
#include <vector>

namespace conduit {
    // the per-frame bind groups of each frame slot, chained through Group::next_in_frame
    template <class Group> class frame_groups {
    public:
        using pool = handle_pool<bind_group_tag, Group>;

        explicit frame_groups(uint32_t slots) : heads_(slots) {}

        void add(pool& groups, uint32_t slot, bind_group_handle group) {
            uint32_t& next = groups.get(group)->next_in_frame;
            next = heads_[slot].load();
            while (!heads_[slot].compare_exchange_weak(next, group.value)) {}
        }

        uint32_t release(pool& groups, uint32_t slot) {
            uint32_t released = 0;
            bind_group_handle group{heads_[slot].exchange(0)};
            while (const Group* g = groups.get(group)) {
                const bind_group_handle next{g->next_in_frame};
                groups.free(group);
                group = next;
                released++;
            }
            return released;
        }

    private:
        std::vector<std::atomic<uint32_t>> heads_;
    };
}
