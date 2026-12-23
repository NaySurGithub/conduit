#include "common/command_state.hpp"
#include "common/subresource_states.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                       \
            std::abort();                                                                                              \
        }                                                                                                              \
    } while (0)

static void check_descriptor_runs() {
    std::array<std::array<uint32_t, 3>, 4> offsets{};
    std::array<uint32_t, 4> counts{};
    for (uint32_t i = 0; i < offsets.size(); ++i) {
        const std::array values{i * 10, i * 10 + 1, i * 10 + 2};
        for (size_t n = 0; n <= values.size(); ++n) {
            const auto next = std::span(values).first(n);
            const bool changed = !std::equal(next.begin(), next.end(), offsets[i].begin());
            CHECK(conduit::detail::update_dynamic_offsets(offsets[i], next) == changed);
            CHECK(!conduit::detail::update_dynamic_offsets(offsets[i], next));
        }
    }
    for (unsigned pattern = 0; pattern < 256; ++pattern) {
        for (unsigned i = 0; i < 4; ++i)
            counts[i] = (pattern >> (2 * i)) & 3;
        for (unsigned mask = 0; mask < 16; ++mask) {
            unsigned remaining = mask;
            conduit::detail::bind_descriptor_runs(
                mask, counts, offsets, [&](unsigned first, unsigned count, unsigned size, const uint32_t* data) {
                    CHECK(remaining && first == static_cast<unsigned>(std::countr_zero(remaining)));
                    CHECK(count == static_cast<unsigned>(std::countr_one(remaining >> first)));
                    unsigned at = 0;
                    for (unsigned i = first; i < first + count; ++i) {
                        remaining &= ~(1u << i);
                        for (unsigned j = 0; j < counts[i]; ++j) {
                            CHECK(at < size && data && data[at] == i * 10 + j);
                            ++at;
                        }
                    }
                    CHECK(at == size);
                });
            CHECK(!remaining);
        }
    }
}

int main() {
    check_descriptor_runs();
    std::mt19937 rng(123954u);
    using conduit::detail::subresource_states;
    for (unsigned size : {1u, 2u, 17u, 128u, 1024u, 4096u}) {
        subresource_states<unsigned> states;
        states.assign(size, 0);
        std::vector<unsigned> expected(size, 0);
        for (int step = 0; step < 20000; ++step) {
            unsigned value = rng() % 7;
            if (rng() % 7 == 0) {
                states.assign(size, value);
                std::fill(expected.begin(), expected.end(), value);
            } else {
                unsigned i = rng() % size;
                states.set(i, value);
                expected[i] = value;
            }
            const bool uniform =
                std::all_of(expected.begin(), expected.end(), [&](auto v) { return v == expected[0]; });
            const auto actual = states.uniform();
            CHECK(actual.has_value() == uniform);
            if (actual)
                CHECK(*actual == expected[0]);
            for (unsigned i = 0; i < size; ++i)
                CHECK(states.get(i) == expected[i]);
            if (step % 17 == 0) {
                const unsigned target = rng() % 7;
                size_t next = 0;
                states.for_each_not(target, [&](size_t at, unsigned before) {
                    while (next < expected.size() && expected[next] == target)
                        ++next;
                    CHECK(next < expected.size() && at == next && before == expected[next]);
                    ++next;
                });
                while (next < expected.size() && expected[next] == target)
                    ++next;
                CHECK(next == expected.size());
                CHECK(states.is_uniform(target) == (uniform && expected[0] == target));
            }
        }
        // Resolve-style restore of a previously mixed texture.
        for (unsigned i = 0; i < size; ++i)
            states.set(i, i % 3);
        states.assign(size, 5);
        for (unsigned i = 0; i < size; ++i)
            states.set(i, i % 3);
        for (unsigned i = 0; i < size; ++i)
            CHECK(states.get(i) == i % 3);
        for (unsigned i = 0; i < size; ++i)
            states.set(i, 4);
        CHECK(states.uniform() == 4);
    }
    // Sparse divergent mips in a large atlas: exact ordered native barriers.
    subresource_states<unsigned> atlas;
    constexpr unsigned atlas_size = 32768;
    atlas.assign(atlas_size, 0);
    for (unsigned i : {0u, 63u, 64u, 105u, 2048u, atlas_size - 1})
        atlas.set(i, 2);
    atlas.set(105, 0);
    const std::vector<size_t> changed{0, 63, 64, 2048, atlas_size - 1};
    std::vector<size_t> found;
    atlas.for_each_not(0, [&](size_t i, unsigned before) {
        CHECK(before == 2);
        found.push_back(i);
    });
    CHECK(found == changed);
    atlas.assign(atlas_size, 0);
    CHECK(atlas.is_uniform(0));
    atlas.for_each_not(0, [&](size_t, unsigned) { CHECK(false); });

    // Replay commands can contain unaligned offsets. Model queued descriptor
    // updates, pipeline-layout changes, and native-state invalidation, with
    // multiple updates before a draw. Static bindings must never be skipped
    // when the whole set is dirty.
    using conduit::detail::group_update;
    std::array<uint32_t, 8> staged{}, expected_offsets{};
    uint32_t staged_count = 0, expected_count = 0, group = 0, native_group = 0;
    uint32_t layout = 0, native_layout = 0;
    std::array<uint32_t, 8> native_offsets{};
    uint32_t native_count = 0;
    bool dirty = true, full = true;
    uint64_t old_visits = 0, new_visits = 0;
    constexpr unsigned static_bindings = 12, dynamic_bindings = 2;
    bool old_dirty = true;
    for (unsigned i = 0; i < 100000; ++i) {
        if (i % 127 == 0) {
            ++layout;
            dirty = full = old_dirty = true;
        }
        if (i % 211 == 0) {
            native_group = ~0u;
            dirty = full = old_dirty = true;
        }
        const uint32_t next_group = i % 17 == 0 ? rng() % 5 : group;
        uint32_t n = expected_count;
        auto wanted = expected_offsets;
        if (i % 5 == 0)
            n = rng() % 12;
        if (i % 3 == 0)
            wanted[rng() % wanted.size()] = rng();
        std::array<uint8_t, 1 + 8 * sizeof(uint32_t)> bytes{};
        const uint32_t clamped = std::min(n, 8u);
        std::memcpy(bytes.data() + 1, wanted.data(), clamped * sizeof(uint32_t));
        const bool changed_group = group != next_group;
        const bool changed_offsets = expected_count != clamped ||
                                     !std::equal(wanted.begin(), wanted.begin() + clamped, expected_offsets.begin());
        const auto update =
            conduit::detail::update_group_offsets(changed_group, staged, staged_count, bytes.data() + 1, n);
        CHECK(update == (changed_group     ? group_update::full
                         : changed_offsets ? group_update::dynamic
                                           : group_update::none));
        expected_count = clamped;
        std::copy_n(wanted.begin(), clamped, expected_offsets.begin());
        CHECK(staged_count == expected_count &&
              std::equal(staged.begin(), staged.begin() + staged_count, expected_offsets.begin()));
        group = next_group;
        dirty |= update != group_update::none;
        full |= update == group_update::full;
        old_dirty = true; // old replayer visited every binding for every set command
        if (i % 7 == 0)
            continue;
        if (old_dirty)
            old_visits += static_bindings + dynamic_bindings;
        if (dirty) {
            if (full) {
                native_group = group;
                native_layout = layout;
            }
            native_offsets = staged;
            native_count = staged_count;
            new_visits += full ? static_bindings + dynamic_bindings : dynamic_bindings;
        }
        CHECK(native_group == group && native_layout == layout && native_count == expected_count);
        CHECK(std::equal(native_offsets.begin(), native_offsets.begin() + native_count, expected_offsets.begin()));
        dirty = full = old_dirty = false;
    }
    CHECK(new_visits < old_visits);
    std::printf("100000 GLES binding replay comparisons: %llu -> %llu simulated binding visits\n",
                static_cast<unsigned long long>(old_visits), static_cast<unsigned long long>(new_visits));
    // The graphics/compute root spaces survive switching bind points and
    // render pass boundaries, but native invalidation clears both.
    conduit::detail::native_binding_cache<uint32_t, uint32_t> bindings;
    uint32_t actual_pso = 0;
    std::array<uint32_t, 2> actual_roots{};
    unsigned old_root_binds = 0, new_root_binds = 0;
    uint32_t old_root = 0;
    bool old_compute = false;
    for (unsigned i = 0; i < 100000; ++i) {
        if (i % 97 == 0) {
            bindings.reset();
            actual_pso = 0;
            actual_roots = {};
            old_root = 0;
        }
        const bool compute = (i % 11) < 3;
        const uint32_t root = 1 + uint32_t((i / 113) % 3) + unsigned(compute) * 4;
        const uint32_t pso = root * 10 + 1 + uint32_t(i / 9 % 5);
        const bool bind_pso = bindings.update_pipeline(pso);
        CHECK(bind_pso == (actual_pso != pso));
        if (bind_pso)
            actual_pso = pso;
        if (bindings.update_root(compute, root)) {
            actual_roots[compute] = root;
            ++new_root_binds;
        }
        if (old_root != root || old_compute != compute) {
            ++old_root_binds;
            old_root = root;
            old_compute = compute;
        }
        CHECK(actual_pso == pso && actual_roots[compute] == root);
    }
    CHECK(new_root_binds < old_root_binds);
    std::printf("100000 graphics/compute state comparisons: %u -> %u simulated root bindings\n", old_root_binds,
                new_root_binds);
    conduit::detail::root_constant_cache<32> cache;
    std::array<uint32_t, 32> wanted{}, native{};
    unsigned long long full_words = 0, sent_words = 0;
    for (unsigned step = 0; step < 100000; ++step) {
        const unsigned count = (step / 1000 % 2) ? 12 : 32;
        if (step % 91 == 0) {
            cache.reset();
            native.fill(0xdeadbeef);
        }
        if (step % 5)
            wanted[rng() % count] = rng();
        const auto r = cache.update(std::span(wanted).first(count));
        CHECK(r.first <= count && r.count <= count - r.first);
        std::copy_n(wanted.begin() + r.first, r.count, native.begin() + r.first);
        CHECK(std::equal(wanted.begin(), wanted.begin() + count, native.begin()));
        full_words += count;
        sent_words += r.count;
    }
    CHECK(sent_words < full_words);
    std::printf("120000 randomized texture state updates; 100000 root updates: %llu -> %llu DWORDs\n", full_words,
                sent_words);
}
