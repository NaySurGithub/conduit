#include <conduit/submission.hpp>

#include <algorithm>
#include <array>

namespace conduit {
    bool indirect_draw_batch::add(const indexed_draw_range& input) {
        if (!input.args || !input.count || input.offset % 4 ||
            indexed_draw_stride(input.stride) < sizeof(draw_indexed_indirect_command) || input.stride % 4)
            return false;
        if (!ranges_.empty() && merge_indexed_draw_ranges(ranges_.back(), input))
            return true;
        auto range = input;
        range.stride = indexed_draw_stride(range.stride);
        ranges_.push_back(range);
        return true;
    }

    bool indirect_draw_batch::record(device& dev, command_list& list) const {
        if (!dev.caps().features.indexed_indirect || list.queue() != queue_type::graphics)
            return false;
        const buffer_desc* desc = nullptr;
        buffer_handle previous{};
        for (const auto& range : ranges_) {
            if (previous != range.args) {
                desc = dev.get_desc(range.args);
                previous = range.args;
            }
            if (!desc || !valid_indexed_draw_range(*desc, range))
                return false;
        }
        for (const auto& range : ranges_)
            list.draw_indexed_indirect(range.args, range.offset, range.count, range.stride);
        return true;
    }

    static bool validate_cull(device& dev, command_list& list, const gpu_cull_job& job, bool dispatch) {
        const auto& f = dev.caps().features;
        const auto* args = dev.get_desc(job.draws.args);
        if (!f.compute_dispatch || !f.indexed_indirect ||
            (list.queue() != queue_type::graphics &&
             !(dispatch && list.queue() == queue_type::compute && f.async_compute)) ||
            !args || !has(args->usage, buffer_usage::storage) || args->memory != memory_class::gpu_only ||
            !valid_indexed_draw_range(*args, job.draws) || !job.groups_x || !job.groups_y || !job.groups_z)
            return false;
        if (job.mode == gpu_draw_mode::fixed_slots)
            return true;
        if (job.mode != gpu_draw_mode::compact_count || !f.draw_indirect_count || !f.multi_draw_indirect ||
            job.count_buffer == job.draws.args || job.count_offset % 4 ||
            job.draws.count > dev.caps().limits.max_indirect_draw_count ||
            (dev.get_api() == api::webgpu &&
             indexed_draw_stride(job.draws.stride) != sizeof(draw_indexed_indirect_command)))
            return false;
        const auto* count = dev.get_desc(job.count_buffer);
        return count && count->memory == memory_class::gpu_only && has(count->usage, buffer_usage::storage) &&
               has(count->usage, buffer_usage::indirect) && has(count->usage, buffer_usage::copy_dst) &&
               job.count_offset <= count->size && count->size - job.count_offset >= 4;
    }

    bool record_gpu_cull(device& dev, command_list& list, const gpu_cull_job& job) {
        if (!validate_cull(dev, list, job, true))
            return false;
        const bool compact = job.mode == gpu_draw_mode::compact_count;
        const buffer_barrier prepare[] = {{job.draws.args, job.args_before, state::shader_write},
                                          {job.count_buffer, job.count_before, state::copy_dst}};
        list.barrier({}, std::span(prepare, compact ? 2u : 1u));
        if (compact) {
            list.fill_buffer(job.count_buffer, job.count_offset, 4, 0);
            list.barrier(buffer_barrier{job.count_buffer, state::copy_dst, state::shader_write});
        }
        list.dispatch(job.groups_x, job.groups_y, job.groups_z);
        const buffer_barrier ready[] = {{job.draws.args, state::shader_write, state::indirect_argument},
                                        {job.count_buffer, state::shader_write, state::indirect_argument}};
        list.barrier({}, std::span(ready, compact ? 2u : 1u));
        return true;
    }

    bool record_gpu_draws(device& dev, command_list& list, const gpu_cull_job& job) {
        if (!validate_cull(dev, list, job, false))
            return false;
        const auto& r = job.draws;
        const uint32_t stride = indexed_draw_stride(r.stride);
        if (job.mode == gpu_draw_mode::compact_count)
            list.draw_indexed_indirect_count(r.args, r.offset, job.count_buffer, job.count_offset, r.count, stride);
        else
            list.draw_indexed_indirect(r.args, r.offset, r.count, stride);
        return true;
    }
}
