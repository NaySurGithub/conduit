#include "common/mip_chain.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdio>

using namespace conduit;

static void check(bool ok) {
    if (!ok)
        std::abort();
}

static void verify(uint32_t levels, state read, state write, state initial = state::copy_dst,
                   state final = state::copy_dst) {
    std::array<state, 32> states;
    states.fill(initial);
    uint32_t batches = 0, passes = 0;
    detail::record_mip_chain(
        {}, levels, {read, write, initial, final},
        [&](std::span<const texture_barrier> barriers) {
            ++batches;
            check(!barriers.empty() && barriers.size() <= 2);
            for (const auto& b : barriers) {
                check(b.before != b.after && b.range.base_layer == 0 && b.range.layer_count == 1);
                check(b.src_queue == queue_type::graphics && b.dst_queue == queue_type::graphics);
                const auto end = b.range.base_mip + b.range.mip_count;
                check(end <= levels);
                for (auto i = b.range.base_mip; i < end; ++i) {
                    check(states[i] == b.before);
                    states[i] = b.after;
                }
            }
        },
        [&](uint32_t level) {
            check(level == ++passes && level < levels);
            check(states[level - 1] == read && states[level] == write);
        });
    check(batches == (levels > 1 ? levels : 0));
    check(passes == (levels ? levels - 1 : 0));
    for (unsigned i = 0; i < states.size(); ++i)
        check(states[i] == (levels > 1 && i < levels ? final : initial));
}

int main() {
    for (uint32_t levels = 0; levels <= 32; ++levels) {
        verify(levels, state::copy_src, state::copy_dst);
        verify(levels, state::shader_read_fragment, state::color_target);
        verify(levels, state::shader_read_fragment, state::depth_write);
        for (auto initial : {state::copy_dst, state::color_target, state::depth_write, state::shader_read,
                             state::shader_write, state::copy_src, state::depth_read_sampled}) {
            verify(levels, state::copy_src, state::copy_dst, initial, state::shader_read);
            verify(levels, state::shader_read, state::color_target, initial, state::shader_read);
            verify(levels, state::shader_read, state::depth_write, initial, state::shader_read);
        }
    }
    std::puts("Vulkan blit and D3D12 color/depth mip transitions passed");
}
