#pragma once
#include <conduit/submission.hpp>
#include <conduit/upload_order.hpp>
#include <numeric>

namespace conduit::detail {
    // Sort indices, leaving uploads intact for retry after validation failures.
    inline void upload_order(std::span<const buffer_upload> copies, std::vector<size_t>& order) {
        order.resize(copies.size());
        std::iota(order.begin(), order.end(), size_t{0});
        order_uploads<true>(
            order, [&](size_t i) { return copies[i].dst.value; }, [&](size_t i) { return copies[i].dst_offset; });
    }
}
