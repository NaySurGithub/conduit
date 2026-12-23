#pragma once
#include <algorithm>
#include <bit>
#include <array>
#include <span>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace conduit::detail {
    // Stage push constants without reissuing an identical value. Invalidation
    // remains the backend's responsibility: a dirty flag is never cleared here.
    inline bool update_push_bytes(void* storage, uint32_t capacity, uint32_t& used, bool& dirty, const void* source,
                                  uint32_t bytes, uint32_t offset) {
        if (offset > capacity || bytes > capacity - offset || (bytes && !source))
            return false;
        const uint32_t end = offset + bytes;
        auto* dest = static_cast<uint8_t*>(storage) + offset;
        if (bytes && end <= used && std::memcmp(dest, source, bytes) == 0)
            return true;
        if (bytes)
            std::memcpy(dest, source, bytes);
        used = (std::max)(used, end);
        dirty = true;
        return true;
    }

    // Emit only contiguous dirty runs. Handles bit 31 and a fully set mask
    // without an undefined 32-bit shift.
    template <class Fn> void for_each_dirty_run(uint32_t dirty, Fn&& emit) {
        while (dirty) {
            const uint32_t first = static_cast<uint32_t>(std::countr_zero(dirty));
            const uint32_t count = static_cast<uint32_t>(std::countr_one(dirty >> first));
            emit(first, count);
            const uint32_t run = count == 32 ? ~0u : ((1u << count) - 1u) << first;
            dirty &= ~run;
        }
    }

    // The group and offset count have already been validated. Java draws normally
    // advance one uniform ring offset while the texture set has no offsets.
    template <size_t Capacity>
    bool update_dynamic_offsets(std::array<uint32_t, Capacity>& cached, std::span<const uint32_t> next) {
        if (next.empty())
            return false;
        if (next.size() == 1) {
            if (cached[0] == next[0])
                return false;
            cached[0] = next[0];
            return true;
        }
        if (std::equal(next.begin(), next.end(), cached.begin()))
            return false;
        std::copy(next.begin(), next.end(), cached.begin());
        return true;
    }

    // Descriptor sets are already contiguous. Gather offsets only when multiple
    // sets in the same run supply dynamic bindings.
    template <size_t Sets, size_t Capacity, class Emit>
    void bind_descriptor_runs(uint32_t dirty, const std::array<uint32_t, Sets>& counts,
                              const std::array<std::array<uint32_t, Capacity>, Sets>& offsets, Emit&& emit) {
        for_each_dirty_run(dirty, [&](uint32_t first, uint32_t count) {
            std::array<uint32_t, Sets * Capacity> packed;
            const uint32_t* data = nullptr;
            uint32_t size = 0;
            for (uint32_t i = first; i < first + count; ++i) {
                if (!counts[i])
                    continue;
                if (!size) {
                    data = offsets[i].data();
                } else {
                    if (data != packed.data()) {
                        std::copy_n(data, size, packed.data());
                        data = packed.data();
                    }
                    std::copy_n(offsets[i].data(), counts[i], packed.data() + size);
                }
                size += counts[i];
            }
            emit(first, count, size, data);
        });
    }

    enum class group_update { none, dynamic, full };

    // The recorded command stream is byte-aligned. Compare its offsets
    // without an unaligned uint32_t load; a pending full rebind remains full.
    template <size_t Capacity>
    group_update update_group_offsets(bool group_changed, std::array<uint32_t, Capacity>& offsets, uint32_t& count,
                                      const uint8_t* next, uint32_t next_count) {
        next_count = (std::min)(next_count, static_cast<uint32_t>(Capacity));
        const size_t bytes = size_t{next_count} * sizeof(uint32_t);
        if (!group_changed && count == next_count && (!bytes || std::memcmp(offsets.data(), next, bytes) == 0))
            return group_update::none;
        if (bytes)
            std::memcpy(offsets.data(), next, bytes);
        count = next_count;
        return group_changed ? group_update::full : group_update::dynamic;
    }

    struct constant_range {
        uint32_t first = 0, count = 0;
    };

    // Native constants persist until the signature/layout/native state changes.
    // A single contiguous update avoids additional API calls for sparse changes.
    template <size_t Capacity> class root_constant_cache {
    public:
        void reset() { valid_ = false; }
        constant_range update(std::span<const uint32_t> words) {
            if (words.size() > Capacity)
                return {};
            uint32_t first = 0, end = static_cast<uint32_t>(words.size());
            if (valid_ && used_ == end) {
                while (first < end && words[first] == sent_[first])
                    ++first;
                while (end > first && words[end - 1] == sent_[end - 1])
                    --end;
            }
            std::copy(words.begin() + first, words.begin() + end, sent_.begin() + first);
            valid_ = true;
            used_ = static_cast<uint32_t>(words.size());
            return {first, end - first};
        }

    private:
        std::array<uint32_t, Capacity> sent_{};
        uint32_t used_ = 0;
        bool valid_ = false;
    };

    // Graphics and compute have separate root arguments, but one active PSO.
    template <class Pipeline, class Root> struct native_binding_cache {
        Pipeline pipeline{};
        std::array<Root, 2> roots{};
        bool update_pipeline(Pipeline next) {
            if (pipeline == next)
                return false;
            pipeline = next;
            return true;
        }
        bool update_root(bool compute, Root next) {
            auto& root = roots[compute];
            if (root == next)
                return false;
            root = next;
            return true;
        }
        void reset() { *this = {}; }
    };

    // Cache only a successful validation at an unchanged validator version.
    // Failed checks and concurrent version changes are never cached.
    template <class Handle> struct validation_stamp {
        Handle handle{};
        uint64_t version = 0;
        template <class Validator, class Check> void validate(Handle next, Validator& validator, Check&& check) {
            const uint64_t before = validator.version();
            if (handle == next && version == before && version != 0)
                return;
            handle = next;
            version = 0;
            if (check() && validator.version() == before)
                version = before;
        }
    };
}
