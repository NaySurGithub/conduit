#include "common/native_buffer_range.hpp"
#include <cstdio>

using namespace conduit;
using namespace conduit::detail;

int main() {
    buffer_desc d;
    d.size = 64;
    d.usage = buffer_usage::vertex | buffer_usage::index | buffer_usage::indirect;
    if (!valid_native_buffer_view(d, 0, buffer_usage::vertex, 1) ||
        !valid_native_buffer_view(d, 60, buffer_usage::index, 4) ||
        valid_native_buffer_view(d, 63, buffer_usage::index, 2) ||
        valid_native_buffer_view(d, 64, buffer_usage::vertex, 1) ||
        valid_native_buffer_view(d, UINT64_MAX, buffer_usage::vertex, 1) || !valid_dispatch_arguments(d, 52) ||
        valid_dispatch_arguments(d, 56) || valid_dispatch_arguments(d, 1) || valid_dispatch_arguments(d, UINT64_MAX))
        return 1;
    d.size = uint64_t{UINT32_MAX} + 1;
    if (valid_native_buffer_view(d, 0, buffer_usage::vertex, 1) ||
        !valid_native_buffer_view(d, 4, buffer_usage::vertex, 1))
        return 2;
    d.usage = buffer_usage::copy_src;
    if (valid_native_buffer_view(d, 4, buffer_usage::vertex, 1) || valid_dispatch_arguments(d, 0))
        return 3;
    if (!valid_native_indexed_range(64, 2, 31, 1) || !valid_native_indexed_range(64, 4, 16, 0) ||
        valid_native_indexed_range(64, 4, 16, 1) || valid_native_indexed_range(64, 2, UINT32_MAX, 1) ||
        valid_native_indexed_range(64, 2, 1, UINT32_MAX) || valid_native_indexed_range(64, 0, 0, 0) ||
        valid_native_indexed_range(64, 1, 0, 1) || valid_native_indexed_range(3, 4, 0, 1))
        return 4;
    d.size = uint64_t{UINT32_MAX} * 4 + 4;
    d.usage = buffer_usage::index;
    if (!valid_buffer_binding(d, 0, buffer_usage::index, 4) ||
        valid_native_buffer_view(d, 0, buffer_usage::index, 4) ||
        !valid_native_indexed_range(d.size, 4, UINT32_MAX, 1) ||
        valid_native_indexed_range(d.size, 4, UINT32_MAX, 2) ||
        valid_buffer_binding(d, 2, buffer_usage::index, 4) ||
        valid_buffer_binding(d, 0, buffer_usage::vertex, 1))
        return 5;
    if (!valid_copy_range(UINT64_MAX, UINT64_MAX, 0) ||
        !valid_copy_range(UINT64_MAX, UINT64_MAX - 4, 4) ||
        valid_copy_range(UINT64_MAX, UINT64_MAX - 4, 5) || valid_copy_range(64, UINT64_MAX, 2) ||
        valid_copy_range(64, 1, UINT64_MAX) || valid_copy_range(64, 65, 0) ||
        !overlapping_copy_ranges(UINT64_MAX - 8, UINT64_MAX - 4, 5) ||
        overlapping_copy_ranges(UINT64_MAX - 8, UINT64_MAX - 4, 4) ||
        overlapping_copy_ranges(0, 0, 0) || !overlapping_copy_ranges(10, 10, 1))
        return 6;
    std::puts("native buffer, indexed draw, dispatch and copy range checks passed");
}
