#include <conduit/queue_graph.hpp>
#include <algorithm>
#include <functional>

namespace conduit {
    static constexpr size_t lane(queue_type queue) noexcept {
        return static_cast<size_t>(queue);
    }

    bool queue_graph::compile(std::span<const queue_graph_node> nodes) {
        // Common buffer and texture slots stay on the stack. Collisions use the full resource ID.
        struct resource_slot {
            uint64_t key = 0;
            history state;
        };
        std::array<resource_slot, 32> local{};
        overflow_history_.clear();
        const auto access_history = [&](uint64_t resource) -> history& {
            const auto index = (resource ^ (resource >> 32)) % local.size();
            auto& slot = local[index];
            if (!slot.key || slot.key == resource) {
                slot.key = resource;
                return slot.state;
            }
            return overflow_history_[resource];
        };
        const auto fail = [&] {
            schedule_.clear();
            overflow_history_.clear();
            return false;
        };
        schedule_.resize(nodes.size());
        using frontier = std::array<size_t, queue_count>;
        std::array<frontier, queue_count> waited{};
        for (auto& q : waited)
            q.fill(no_queue_node);
        ancestry_.resize(nodes.size());
        const auto covers = [](size_t have, size_t need) { return have != no_queue_node && have >= need; };
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto& node = nodes[i];
            if (lane(node.queue) >= queue_count || (node.wait_for_swapchain && node.queue != queue_type::graphics))
                return fail();
            auto& step = schedule_[i];
            step.waits.fill(no_queue_node);
            step.signal = false;
            const auto depend = [&](size_t previous) {
                if (previous == no_queue_node || previous == i)
                    return;
                const auto q = lane(nodes[previous].queue);
                if (q == lane(node.queue))
                    return;
                auto& w = step.waits[q];
                if (w == no_queue_node || previous > w)
                    w = previous;
            };
            for (const auto previous : node.after) {
                if (previous >= i)
                    return fail();
                depend(previous);
            }
            for (const auto& use : node.uses) {
                if (!use.resource || (use.access != queue_access::read && use.access != queue_access::write))
                    return fail();
                auto& h = access_history(use.resource);
                depend(h.writer);
                if (use.access == queue_access::write) {
                    for (const auto reader : h.readers)
                        depend(reader);
                    h.readers.fill(no_queue_node);
                    h.writer = i;
                } else
                    h.readers[lane(node.queue)] = i;
            }
            // FIFO and a wait on a producer also guarantee everything that
            // producer waited on. Avoid redundant native fence operations.
            auto& inherited = waited[lane(node.queue)];
            const auto requested = step.waits;
            for (size_t q = 0; q < queue_count; ++q) {
                const auto previous = requested[q];
                if (previous == no_queue_node)
                    continue;
                bool redundant = covers(inherited[q], previous);
                for (size_t other = 0; !redundant && other < queue_count; ++other) {
                    const auto dependency = requested[other];
                    if (other != q && dependency != no_queue_node && dependency > previous)
                        redundant = covers(ancestry_[dependency][q], previous);
                }
                if (redundant)
                    step.waits[q] = no_queue_node;
            }
            for (size_t q = 0; q < queue_count; ++q) {
                const auto previous = step.waits[q];
                if (previous == no_queue_node)
                    continue;
                schedule_[previous].signal = true;
                for (size_t p = 0; p < queue_count; ++p) {
                    const auto value = ancestry_[previous][p];
                    if (value != no_queue_node && !covers(inherited[p], value))
                        inherited[p] = value;
                }
            }
            inherited[lane(node.queue)] = i;
            ancestry_[i] = inherited;
        }
        return true;
    }

    bool queue_graph::submit(device& dev, std::span<const queue_graph_node> nodes,
                             std::array<fence_op, queue_count>& timelines) {
        if (!compile(nodes))
            return false;
        const auto& caps = dev.caps().features;
        std::array<size_t, queue_count> last;
        last.fill(no_queue_node);
        command_scratch_.clear();
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto& n = nodes[i];
            if (n.lists.empty() || (n.queue == queue_type::compute && !caps.async_compute) ||
                (n.queue == queue_type::copy && !caps.dedicated_copy_queue))
                return false;
            for (auto* list : n.lists)
                if (!list || list->queue() != n.queue)
                    return false;
            command_scratch_.insert(command_scratch_.end(), n.lists.begin(), n.lists.end());
            last[lane(n.queue)] = i;
            if (!caps.gpu_queue_waits &&
                std::ranges::any_of(schedule_[i].waits, [](size_t w) { return w != no_queue_node; }))
                return false;
        }
        // Only the scratch copy is sorted. Submission order comes from the original nodes.
        std::sort(command_scratch_.begin(), command_scratch_.end(), std::less<command_list*>{});
        if (std::adjacent_find(command_scratch_.begin(), command_scratch_.end()) != command_scratch_.end()) {
            return false;
        }
        for (size_t q = 0; q < queue_count; ++q) {
            if (last[q] == no_queue_node || !timelines[q].fence)
                continue;
            for (size_t p = 0; p < q; ++p)
                if (last[p] != no_queue_node && timelines[p].fence == timelines[q].fence)
                    return false;
            schedule_[last[q]].signal = true;
        }
        auto next = timelines;
        signal_values_.assign(nodes.size(), 0);
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (!schedule_[i].signal)
                continue;
            auto& t = next[lane(nodes[i].queue)];
            if (!t.fence || t.value == UINT64_MAX)
                return false;
            signal_values_[i] = ++t.value;
        }
        // Validation already grew the scratch buffer to fit every merged batch.
        for (size_t i = 0; i < nodes.size();) {
            const auto& first = nodes[i];
            std::array<fence_op, queue_count> waits{};
            size_t count = 0;
            for (size_t q = 0; q < queue_count; ++q) {
                const auto previous = schedule_[i].waits[q];
                if (previous != no_queue_node)
                    waits[count++] = {timelines[q].fence, signal_values_[previous]};
            }
            size_t end = i + 1;
            while (end < nodes.size() && nodes[end].queue == first.queue && !schedule_[end - 1].signal &&
                   (!nodes[end].wait_for_swapchain || first.wait_for_swapchain) &&
                   std::ranges::all_of(schedule_[end].waits, [](size_t w) { return w == no_queue_node; }))
                ++end;
            const auto signal = fence_op{timelines[lane(first.queue)].fence, signal_values_[end - 1]};
            auto lists = first.lists;
            if (end != i + 1) {
                command_scratch_.clear();
                for (size_t k = i; k < end; ++k)
                    command_scratch_.insert(command_scratch_.end(), nodes[k].lists.begin(), nodes[k].lists.end());
                lists = command_scratch_;
            }
            dev.submit(first.queue, {lists,
                                     {waits.data(), count},
                                     signal.value ? std::span<const fence_op>(&signal, 1) : std::span<const fence_op>{},
                                     first.wait_for_swapchain});
            i = end;
        }
        timelines = next;
        return true;
    }
}
