#pragma once
#include <conduit/types.hpp>

#include <array>
#include <atomic>
#include <functional>
#include <list>
#include <mutex>
#include <vector>

namespace conduit {
    using queue_serials = std::array<uint64_t, queue_count>;

    // released once every queue has finished the work submitted before destroy(); defer() holds a release back
    // until seal() stamps it with the serials of the frame it was destroyed in, so a resource destroyed while
    // a command list that uses it is still being recorded outlives that list
    class retire_queue {
    public:
        void push(const queue_serials& submitted, std::function<void()> release) {
            std::lock_guard lock(mutex_);
            if (items_.empty() || items_.back().serials != submitted)
                append_batch(submitted);
            items_.back().releases.push_back(std::move(release));
            scan_valid_ = false;
            pending_++;
        }

        void defer(std::function<void()> release) {
            std::lock_guard lock(mutex_);
            open_.push_back(std::move(release));
            pending_++;
        }

        void seal(const queue_serials& submitted) {
            std::lock_guard lock(mutex_);
            if (open_.empty())
                return;
            // Every release made during this frame has the same fence requirements. Keep those requirements
            // once for the whole frame, and exchange buffers with a completed batch instead of copying callbacks.
            append_batch(submitted);
            items_.back().releases.swap(open_);
            scan_valid_ = false;
        }

        template <class Query> void collect_if_pending(Query&& query) {
            // Idle frame polls don't need the queue lock or a driver query.
            if (has_sealed_work_.load(std::memory_order_acquire))
                collect(query());
        }

        void collect(const queue_serials& completed) {
            std::list<batch> running;
            {
                std::lock_guard lock(mutex_);
                if (items_.empty())
                    return;
                // Track one missing prerequisite for each blocked batch.
                // Other queues may advance without making any release possible.
                if (scan_valid_) {
                    bool ready = false;
                    for (size_t i = 0; i < queue_count; ++i)
                        ready |= wake_[i] != 0 && completed[i] >= wake_[i];
                    if (!ready)
                        return;
                }
                wake_.fill(0);
                scan_valid_ = true;
                // Normal frame retirement has componentwise nondecreasing serials.
                // Only use the prefix fast path while that invariant holds; arbitrary
                // push() sequences still scan every batch in insertion order.
                for (auto it = items_.begin(); it != items_.end();) {
                    auto current = it++;
                    if (ready_or_arm(current->serials, completed)) {
                        pending_ -= current->releases.size();
                        running.splice(running.end(), items_, current);
                    } else if (monotone_) {
                        break;
                    }
                }
                if (items_.empty()) {
                    monotone_ = true;
                    has_sealed_work_.store(false, std::memory_order_release);
                }
            }
            invoke(running);
            recycle(running);
        }

        void flush_all() {
            std::list<batch> all;
            std::vector<std::function<void()>> open;
            {
                std::lock_guard lock(mutex_);
                all.splice(all.end(), items_);
                open.swap(open_);
                pending_ = 0;
                scan_valid_ = false;
                monotone_ = true;
                has_sealed_work_.store(false, std::memory_order_release);
            }
            invoke(all);
            for (auto& release : open)
                release();
            open.clear();
            recycle(all);
        }

        size_t pending() const {
            std::lock_guard lock(mutex_);
            return pending_;
        }

    private:
        struct batch {
            queue_serials serials;
            std::vector<std::function<void()>> releases;
        };

        // mutex_ is held by the caller. Recycled batches contain no callbacks, only reusable storage.
        void append_batch(const queue_serials& serials) {
            if (monotone_ && !items_.empty() && !covered(items_.back().serials, serials))
                monotone_ = false;
            if (spare_.empty())
                items_.emplace_back();
            else
                items_.splice(items_.end(), spare_, spare_.begin());
            items_.back().serials = serials;
            if (items_.size() == 1)
                has_sealed_work_.store(true, std::memory_order_release);
        }

        static void invoke(std::list<batch>& batches) {
            for (auto& b : batches)
                for (auto& release : b.releases)
                    release();
        }

        void recycle(std::list<batch>& batches) {
            if (batches.empty())
                return;
            // Both invocation and captured-resource destruction stay outside mutex_: a release may retire
            // another resource, collect another ready batch, or destroy an object that does either. Keep every
            // callback alive until all callbacks in this collection have run, as with the unbatched queue.
            for (auto& b : batches)
                b.releases.clear();
            std::lock_guard lock(mutex_);
            // Bound both the number of spares and the retained bytes after a burst.
            constexpr size_t max_spares = 8;
            constexpr size_t max_capacity = (2u << 20) / sizeof(std::function<void()>);
            for (auto it = batches.begin(); it != batches.end() && spare_.size() < max_spares;) {
                auto current = it++;
                if (current->releases.capacity() <= max_capacity)
                    spare_.splice(spare_.end(), batches, current);
            }
            // Any excess empty batches are destroyed by the caller after this lock is released.
        }

        bool ready_or_arm(const queue_serials& need, const queue_serials& done) {
            for (size_t i = 0; i < queue_count; ++i) {
                if (done[i] >= need[i])
                    continue;
                if (!wake_[i] || need[i] < wake_[i])
                    wake_[i] = need[i];
                return false;
            }
            return true;
        }

        static bool covered(const queue_serials& need, const queue_serials& done) {
            for (size_t i = 0; i < queue_count; i++)
                if (done[i] < need[i])
                    return false;
            return true;
        }

        mutable std::mutex mutex_;
        std::list<batch> items_, spare_;
        std::vector<std::function<void()>> open_;
        std::atomic<bool> has_sealed_work_{false}; // Mirrors !items_.empty(); writers hold mutex_.
        size_t pending_ = 0;
        queue_serials wake_{};
        bool scan_valid_ = false;
        bool monotone_ = true;
    };
}
