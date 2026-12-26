#include <string_view>
#include <conduit/queue_graph.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "mixed";
    using namespace conduit;
    constexpr std::size_t node_count = 24;
    constexpr std::size_t iterations = 10000;
    constexpr std::array queues{queue_type::copy, queue_type::compute, queue_type::graphics};
    std::array<std::array<queue_resource_use, 2>, node_count> uses{};
    std::array<queue_graph_node, node_count> nodes{};
    for (std::size_t index = 0; index < node_count; ++index) {
        uses[index][0] = {1 + index % 16, queue_access::read};
        uses[index][1] = {1 + (index + 1) % 16, queue_access::write};
        nodes[index].queue = mode == "serial" ? queue_type::graphics : queues[index % queues.size()];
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
            if (mode == "varying")
                uses[step % node_count][0].resource = 1 + ((step + step / node_count) % 16);
            if (!graph.compile(nodes)) {
                return 1;
            }
            checksum += graph.steps()[step % node_count].signal;
        }
        const auto elapsed = std::chrono::steady_clock::now() - start;
        sample = std::chrono::duration<double, std::nano>(elapsed).count() / iterations;
    }
    std::ranges::sort(samples);
    std::printf("24 nodes, 16 resources, median %.2f ns/compile, checksum %zu\n", samples[samples.size() / 2],
                checksum);
}
