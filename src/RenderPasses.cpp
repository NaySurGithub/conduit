#include <conduit/submission.hpp>

#include <algorithm>
#include <array>

namespace conduit {
    bool can_fuse_render_passes(const rendering_desc& first, const rendering_desc& next) {
        if (first.color_count != next.color_count || first.color_count > max_color_targets ||
            (!first.color_count && !first.depth.texture))
            return false;
        for (uint32_t i = 0; i < first.color_count; ++i) {
            const auto& a = first.colors[i];
            const auto& b = next.colors[i];
            if (!a.texture || a.texture != b.texture || a.mip != b.mip || a.layer != b.layer || a.resolve ||
                b.resolve || a.store != store_op::store || b.load != load_op::load)
                return false;
        }
        const auto& a = first.depth;
        const auto& b = next.depth;
        return a.texture == b.texture &&
               (!a.texture || (a.mip == b.mip && a.layer == b.layer && a.read_only == b.read_only &&
                               a.store == store_op::store && b.load == load_op::load));
    }

    size_t record_render_passes(command_list& list, std::span<const render_pass_job> jobs) {
        if (list.queue() != queue_type::graphics)
            return 0;
        for (const auto& job : jobs)
            if (job.desc.color_count > max_color_targets || (!job.desc.color_count && !job.desc.depth.texture))
                return 0;
        size_t passes = 0;
        for (size_t i = 0; i < jobs.size();) {
            size_t end = i + 1;
            while (end < jobs.size() && jobs[end].fuse_with_previous &&
                   can_fuse_render_passes(jobs[end - 1].desc, jobs[end].desc))
                ++end;
            auto desc = jobs[i].desc;
            const auto& last = jobs[end - 1].desc;
            for (uint32_t color = 0; color < std::min(desc.color_count, max_color_targets); ++color)
                desc.colors[color].store = last.colors[color].store;
            desc.depth.store = last.depth.store;
            list.begin_rendering(desc);
            for (; i < end; ++i)
                if (jobs[i].record)
                    jobs[i].record(list, jobs[i].context);
            list.end_rendering();
            ++passes;
        }
        return passes;
    }
}
