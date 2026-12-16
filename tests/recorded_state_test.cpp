#include "gles/recorded_state.hpp"
#include <array>
#include <cstdlib>

namespace {
    void check(bool ok) {
        if (!ok)
            std::abort();
    }
}
int main() {
    using namespace conduit;
    gles::recorded_state state;
    std::array<uint32_t, 2> offsets{16, 32};
    const auto bind = [&](bool expected) {
        check(state.pipeline({1}) == expected);
        check(state.vertex(0, {3}, 64) == expected);
        check(state.index({4}, index_type::u16, 12) == expected);
        check(state.scissor({2, 4, 256, 384}) == expected);
        check(state.group(1, {5}, offsets) == expected);
    };
    bind(true);
    for (int i = 0; i < 10000; ++i)
        bind(false);
    state.reset();
    bind(true);
    offsets[1] = 48;
    check(state.group(1, {5}, offsets));
    check(!state.group(1, {5}, offsets));
    check(state.group(1, {5}, {}));
    check(state.group(1, {6}, {}));
    check(state.group(2, {6}, {}));
    check(state.group(max_bind_groups, {6}, {}));
    std::array<uint32_t, max_dynamic_offsets + 1> extra{};
    check(state.group(2, {6}, extra));
    check(state.group(2, {6}, {}));
    check(state.vertex(1, {3}, 64));
    check(state.vertex(0, {3}, 80));
    check(state.vertex(max_vertex_streams, {3}, 80));
    check(state.index({4}, index_type::u32, 12));
    check(state.index({4}, index_type::u32, 16));
    check(state.scissor({2, 4, 257, 384}));
    check(state.pipeline({2}));
    check(state.pipeline({}));
    check(state.pipeline({}));
}
