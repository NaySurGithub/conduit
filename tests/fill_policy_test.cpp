#include "backends.hpp"
#include "common/fill_pattern.hpp"
#include "common/fill_range.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <random>

namespace conduit {
    std::vector<std::string> null_device_take_errors(device& device);
}

using namespace conduit;
using namespace conduit::detail;

int main() {
    if (fill_range(33, 4, 0) != 28 || fill_range(33, 4, UINT64_MAX) != 28 || fill_range(32, 32, 0) != 0 ||
        fill_range(33, 32, 0) != 0 || fill_range(32, 0, 32) != 32 || fill_range(32, 4, 29) || fill_range(32, 1, 4) ||
        fill_range(32, UINT64_MAX, 4) || fill_range(32, 4, UINT64_MAX - 3) || fill_range(UINT64_MAX, UINT64_MAX - 3, 8))
        return 1;
    fill_pattern_cache<4096> cache;
    std::mt19937 rng(137);
    for (unsigned i = 0; i < 20000; ++i) {
        const uint32_t value = i % 3 == 0 ? 0 : i % 5 == 0 ? rng() : 0xdecafbad;
        const size_t n = rng() % 2048;
        const auto data = cache.acquire(n, value);
        if (data.words.size() != n || !std::ranges::all_of(data.words, [&](uint32_t x) { return x == value; }))
            return 2;
    }
    const auto zero = cache.acquire(32, 0);
    const auto other = cache.acquire(32, 42);
    if (cache.acquire(16, 0).words.data() != zero.words.data() ||
        cache.acquire(16, 42).words.data() != other.words.data())
        return 3;

    auto inst = create_instance(api::none);
    device_options options;
    options.state_validation = true;
    auto dev = inst->create_device(options);
    buffer_desc desc;
    desc.size = 33;
    desc.memory = memory_class::upload;
    desc.usage = buffer_usage::copy_dst | buffer_usage::copy_src;
    auto buffer = dev->create_buffer(desc);
    auto* bytes = dev->map(buffer);
    if (!bytes)
        return 4;
    std::memset(bytes, 0x55, 33);
    auto* list = dev->acquire_command_list(queue_type::graphics);
    list->barrier(buffer_barrier{buffer, state::undefined, state::copy_dst});
    list->fill_buffer(buffer, 0, 0, 0x11111111);
    list->fill_buffer(buffer, 8, 8, 0x22222222);
    list->fill_buffer(buffer, 20, UINT64_MAX, 0);
    list->fill_buffer(buffer, 32, 0, 0x33333333);
    dev->submit(queue_type::graphics, list);
    dev->wait_idle();
    if (!null_device_take_errors(*dev).empty())
        return 5;
    std::array<uint8_t, 33> expected{};
    expected.fill(0x11);
    std::fill_n(expected.begin() + 8, 8, 0x22);
    std::fill_n(expected.begin() + 20, 12, 0);
    expected[32] = 0x55;
    if (std::memcmp(bytes, expected.data(), expected.size()) != 0)
        return 6;
    list = dev->acquire_command_list(queue_type::graphics);
    list->fill_buffer(buffer, 3, 4, 0);
    list->fill_buffer(buffer, 4, 3, 0);
    list->fill_buffer(buffer, 32, 4, 0);
    list->fill_buffer(buffer, UINT64_MAX, 4, 0);
    list->fill_buffer(buffer, 4, UINT64_MAX - 3, 0);
    dev->submit(queue_type::graphics, list);
    dev->wait_idle();
    if (null_device_take_errors(*dev).size() < 5 || std::memcmp(bytes, expected.data(), expected.size()) != 0)
        return 7;
    dev->destroy(buffer);
    std::puts("fill ranges, cached patterns and null backend byte preservation passed");
    return 0;
}
