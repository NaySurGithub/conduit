#include <conduit/submission.hpp>

#include <algorithm>
#include <array>

namespace conduit {
    bool frame_compute_chain::init(device& dev) {
        if (owner_)
            return owner_ == &dev;
        const auto& f = dev.caps().features;
        if (!f.async_compute || !f.compute_dispatch || !f.gpu_queue_waits)
            return false;
        const auto graphics = dev.create_fence();
        const auto compute = dev.create_fence();
        if (!graphics || !compute) {
            if (graphics)
                dev.destroy(graphics);
            if (compute)
                dev.destroy(compute);
            return false;
        }
        owner_ = &dev;
        graphics_ = graphics;
        compute_ = compute;
        return true;
    }

    void frame_compute_chain::shutdown() {
        if (!owner_)
            return;
        owner_->destroy(graphics_);
        owner_->destroy(compute_);
        owner_ = nullptr;
        graphics_ = {};
        compute_ = {};
        graphics_value_ = compute_value_ = 0;
        pending_ = released_ = false;
    }

    bool frame_compute_chain::ready() const {
        return owner_ && !pending_ && !released_ && graphics_value_ && graphics_value_ != UINT64_MAX &&
               compute_value_ != UINT64_MAX;
    }

    bool frame_compute_chain::submit_compute(command_list& list) {
        if (!ready() || list.queue() != queue_type::compute)
            return false;
        const fence_op wait{graphics_, graphics_value_};
        const fence_op signal{compute_, ++compute_value_};
        command_list* cmd = &list;
        owner_->submit(queue_type::compute, {{&cmd, 1}, {&wait, 1}, {&signal, 1}, false});
        pending_ = true;
        return true;
    }

    void frame_compute_chain::submit_graphics(device& dev, command_list& list, fence_op extra,
                                              bool wait_for_swapchain) {
        command_list* cmd = &list;
        submit_graphics(dev, std::span<command_list* const>(&cmd, 1), extra, wait_for_swapchain);
    }

    bool frame_compute_chain::submit_independent_graphics(device& dev, std::span<command_list* const> lists,
                                                          fence_op extra, bool wait_for_swapchain) {
        if (owner_ != &dev || !pending_ || lists.empty() ||
            std::ranges::any_of(lists, [](auto* cmd) { return !cmd || cmd->queue() != queue_type::graphics; }))
            return false;
        const auto waits =
            extra.fence && extra.value ? std::span<const fence_op>(&extra, 1) : std::span<const fence_op>{};
        dev.submit(queue_type::graphics, {lists, waits, {}, wait_for_swapchain});
        return true;
    }

    bool frame_compute_chain::submit_graphics_release(device& dev, std::span<command_list* const> lists, fence_op extra,
                                                      bool wait_for_swapchain) {
        if (owner_ != &dev || released_ || graphics_value_ == UINT64_MAX || lists.empty() ||
            std::ranges::any_of(lists, [](auto* cmd) { return !cmd || cmd->queue() != queue_type::graphics; }))
            return false;
        submit_graphics(dev, lists, extra, wait_for_swapchain);
        released_ = true;
        return true;
    }

    void frame_compute_chain::submit_graphics(device& dev, std::span<command_list* const> lists, fence_op extra,
                                              bool wait_for_swapchain) {
        if (lists.empty() ||
            std::ranges::any_of(lists, [](auto* cmd) { return !cmd || cmd->queue() != queue_type::graphics; }))
            return;
        std::array<fence_op, 2> waits{};
        size_t count = 0;
        if (extra.fence && extra.value)
            waits[count++] = extra;
        const bool own = owner_ == &dev;
        if (own && pending_)
            waits[count++] = {compute_, compute_value_};
        fence_op signal{};
        if (own && !released_ && graphics_value_ != UINT64_MAX)
            signal = {graphics_, ++graphics_value_};
        dev.submit(queue_type::graphics,
                   {lists,
                    {waits.data(), count},
                    signal.fence ? std::span<const fence_op>(&signal, 1) : std::span<const fence_op>{},
                    wait_for_swapchain});
        if (own)
            pending_ = released_ = false;
    }
}
