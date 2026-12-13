#pragma once
#include <conduit/device.hpp>

namespace conduit::detail {
    constexpr bool color_mip_format(format_use uses) {
        return has(uses, format_use::sampled) && has(uses, format_use::sampled_linear) &&
               has(uses, format_use::color_target) && !has(uses, format_use::depth_target);
    }

    constexpr bool can_generate_color_mips(const texture_desc& desc, format_use uses) {
        return desc.dim == texture_dim::tex2d && desc.depth_or_layers == 1 && desc.samples == 1 &&
               desc.mips > 1 && has(desc.usage, texture_usage::copy_src) &&
               has(desc.usage, texture_usage::copy_dst) && has(desc.usage, texture_usage::sampled) &&
               has(desc.usage, texture_usage::color_target) && color_mip_format(uses) &&
               has(uses, format_use::mip_blit);
    }
}
