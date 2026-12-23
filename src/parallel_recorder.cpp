#include <conduit/submission.hpp>
#include <conduit/render_profile.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace conduit {
    struct parallel_recorder::impl {
        std::vector<std::thread> pool;
        std::vector<command_list*> lists;
        std::mutex mutex;
        std::array<std::condition_variable, 16> wake;
        std::condition_variable done;
        std::atomic<size_t> next{0};
        std::span<const recording_job> jobs;
        device* dev = nullptr;
        queue_type queue = queue_type::graphics;
        size_t epoch = 0, running = 0, active = 0;
        bool stop = false;

        explicit impl(uint32_t count) {
#ifndef __EMSCRIPTEN__
            if (!count) {
                const auto host = query_system();
                const uint32_t hw =
                    std::max(1u, host.logical_cores ? host.logical_cores : std::thread::hardware_concurrency());
                const uint32_t fast = host.performance_cores ? std::min(host.performance_cores, hw) : hw;
                count = fast > 2 ? std::min(fast - 2, host.mobile() ? 2u : 4u) : 0;
            }
            count = std::min(count, 16u);
            try {
                for (uint32_t i = 0; i < count; ++i)
                    pool.emplace_back([this, i] { worker(i); });
            } catch (...) {
                shutdown();
                throw;
            }
#else
            (void)count;
#endif
        }
        ~impl() { shutdown(); }
        void shutdown() {
            {
                std::lock_guard lock(mutex);
                stop = true;
            }
            for (size_t i = 0; i < pool.size(); ++i)
                wake[i].notify_one();
            for (auto& thread : pool)
                thread.join();
        }
        void record_one(size_t i) {
            command_list* list;
            try {
                list = dev->acquire_command_list(queue);
            } catch (...) {
                // A missing list prevents the owner from submitting a partial batch.
                lists[i] = nullptr;
                return;
            }
            lists[i] = list;
            if (list && jobs[i].record)
                jobs[i].record(*list, jobs[i].context);
        }
        void run() {
            for (;;) {
                const size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= jobs.size())
                    return;
                record_one(i);
            }
        }
        void worker(size_t index) {
            size_t seen = 0;
            for (;;) {
                std::unique_lock lock(mutex);
                wake[index].wait(lock, [&] { return stop || (index < active && seen != epoch); });
                if (stop)
                    return;
                seen = epoch;
                ++running;
                lock.unlock();
                run();
                lock.lock();
                if (--running == 0)
                    done.notify_one();
            }
        }
    };

    parallel_recorder::parallel_recorder(uint32_t workers) : impl_(std::make_unique<impl>(workers)) {}
    parallel_recorder::~parallel_recorder() = default;
    uint32_t parallel_recorder::workers() const {
        return static_cast<uint32_t>(impl_->pool.size());
    }
    std::span<command_list* const> parallel_recorder::record(device& dev, queue_type queue,
                                                             std::span<const recording_job> jobs, bool independent) {
        auto& p = *impl_;
        p.lists.resize(jobs.size());
        p.dev = &dev;
        p.queue = queue;
        p.jobs = jobs;
        const auto backend = dev.get_api();
        const bool parallel = independent && jobs.size() >= 2 && !p.pool.empty() &&
                              (backend == api::vulkan || backend == api::d3d12 || backend == api::none ||
                               ((backend == api::gles || backend == api::opengl) && queue == queue_type::graphics));
        if (!parallel) {
            for (size_t i = 0; i < jobs.size(); ++i)
                p.record_one(i);
            return p.lists;
        }
        p.next.store(0, std::memory_order_relaxed);
        {
            // The caller records work too. Wake at most one worker per
            // remaining job instead of making the entire pool contend for it.
            const size_t active = std::min(p.pool.size(), jobs.size() - 1);
            {
                std::lock_guard lock(p.mutex);
                p.active = active;
                ++p.epoch;
            }
            for (size_t i = 0; i < active; ++i)
                p.wake[i].notify_one();
        }
        p.run();
        {
            std::unique_lock lock(p.mutex);
            // All indices have been claimed. Close admission before waiting:
            // a worker that has not started cannot hold up a completed batch.
            // Workers already recording must finish before jobs/lists are reused.
            p.active = 0;
            p.done.wait(lock, [&] { return p.running == 0; });
        }
        return p.lists;
    }
}
