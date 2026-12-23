#include <conduit/queue_graph.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>

int main() {
    using namespace conduit;
    constexpr std::size_t nodeCount = 24;
    constexpr std::size_t iterations = 10000;
    constexpr std::array queues{queue_type::copy, queue_type::compute, queue_type::graphics};
    std::array<std::array<queue_resource_use, 2>, nodeCount> uses{};
    std::array<queue_graph_node, nodeCount> nodes{};
    for (std::size_t index = 0; index < nodeCount; ++index) {
        uses[index][0] = {1 + index % 16, queue_access::read};
        uses[index][1] = {1 + (index + 1) % 16, queue_access::write};
        nodes[index].queue = queues[index % queues.size()];
        nodes[index].uses = uses[index];
    }

    queue_graph graph;
    if (!graph.compile(nodes)) {
        return 1;
    }
    std::array<double, 9> samples{};
    std::size_t checksum = 0;
    for (auto& sample : samples) {
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t step = 0; step < iterations; ++step) {
            if (!graph.compile(nodes)) {
                return 1;
            }
            checksum += graph.steps()[step % nodeCount].signal;
        }
        const auto elapsed = std::chrono::steady_clock::now() - start;
        sample = std::chrono::duration<double, std::nano>(elapsed).count() / iterations;
    }
    std::ranges::sort(samples);
    std::printf("24 nodes, 16 resources, median %.2f ns/compile, checksum %zu\n", samples[samples.size() / 2],
                checksum);
}
