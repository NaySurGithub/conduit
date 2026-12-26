// Compare with the same fixture and each revision's own headers and library.
#include "common/frame_groups.hpp"
#include <conduit/queue_graph.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
using namespace conduit;
template <class Setup, class Work> void measure(const char* name, Setup setup, Work work) {
    using clock_type = std::chrono::steady_clock;
    std::vector<double> times;
    uint64_t hash = 0;
    for (unsigned i = 0; i < 630; ++i) {
        setup(i);
        auto t = clock_type::now();
        hash = hash * 131 + work(i);
        auto elapsed = clock_type::now() - t;
        if (i >= 30)
            times.push_back(std::chrono::duration<double, std::micro>(elapsed).count());
    }
    std::ranges::sort(times);
    std::printf("%s %.3f %.3f %llx\n", name, times[299], times[593], (unsigned long long)hash);
}
int main() {
    struct group {
        uint32_t next_in_frame;
        uint64_t data[8];
    };
    frame_groups<group> frames(3);
    frame_groups<group>::pool pool;
    measure(
        "frame_release",
        [&](unsigned i) {
            for (unsigned j = 0; j < 4096; ++j)
                frames.add(pool, i % 3, pool.alloc({}));
        },
        [&](unsigned i) { return frames.release(pool, i % 3); });
    if (pool.live())
        return 1;
    queue_graph graph;
    std::array<queue_graph_node, 256> nodes{};
    std::array<std::array<queue_resource_use, 2>, 256> uses{};
    for (unsigned i = 0; i < nodes.size(); ++i) {
        uses[i][0] = {1 + ((i + 255) % 256), queue_access::read};
        uses[i][1] = {1 + i, queue_access::write};
        nodes[i].queue = static_cast<queue_type>(i % 3);
        nodes[i].uses = uses[i];
    }
    measure(
        "changing_graph", [&](unsigned i) { uses[0][0].resource = 1 + (i % 255); },
        [&](unsigned i) {
            if (!graph.compile(nodes))
                std::abort();
            return graph.steps()[i % 256].signal;
        });
}
