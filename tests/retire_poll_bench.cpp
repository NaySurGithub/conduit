#include "common/retire_queue.hpp"
#include <chrono>
#include <cstdio>
#include <vector>
#include <algorithm>
using namespace conduit;
int main() {
    retire_queue queue;
    constexpr uint32_t batches = 12000, polls = 5000;
    uint32_t released = 0;
    for (uint32_t i = 1; i <= batches; ++i) {
        queue_serials serial{};
        serial[0] = i;
        queue.push(serial, [&] { ++released; });
    }
    queue_serials stalled{};
    queue.collect(stalled);
    std::vector<double> times;
    for (int trial = 0; trial < 5; ++trial) {
        const auto begin = std::chrono::steady_clock::now();
        for (uint32_t i = 0; i < polls; ++i)
            queue.collect(stalled);
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    }
    if (released != 0 || queue.pending() != batches)
        return 1;
    // New work with identical completion values must invalidate the poll cache.
    queue.push(stalled, [&] { ++released; });
    queue.collect(stalled);
    if (released != 1 || queue.pending() != batches)
        return 2;
    queue.defer([&] { ++released; });
    queue.seal(stalled);
    queue.collect(stalled);
    if (released != 2)
        return 3;
    queue.flush_all();
    if (released != batches + 2 || queue.pending() != 0)
        return 4;
    // Out-of-order dependencies, a moving unrelated queue, and a
    // prerequisite that moves to a second queue after the first wake.
    for (uint32_t i = batches; i; --i) {
        queue_serials serial{};
        serial[0] = i;
        serial[1] = 5;
        queue.push(serial, [&] { ++released; });
    }
    auto start = std::chrono::steady_clock::now();
    for (uint32_t i = 0; i < polls; ++i) {
        stalled[2] = i;
        queue.collect(stalled);
    }
    auto moving = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    stalled[0] = batches / 2;
    queue.collect(stalled);
    if (queue.pending() != batches)
        return 5;
    stalled[1] = 5;
    queue.collect(stalled);
    if (queue.pending() != batches / 2)
        return 6;
    stalled[0] = batches;
    queue.collect(stalled);
    if (queue.pending() || released != 2 * batches + 2)
        return 7;
    std::printf("moving unrelated queue %.4f ms\n", moving);
    std::sort(times.begin(), times.end());
    std::printf("%u outstanding batches, %u unchanged polls, median %.4f ms (5 trials), all %u callbacks released "
                "exactly once\n",
                batches, polls, times[2], released);
}
