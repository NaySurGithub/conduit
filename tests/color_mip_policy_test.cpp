#include "common/color_mip_policy.hpp"
#include <cstdio>
using namespace conduit;
int main() {
    const auto color = format_use::sampled | format_use::sampled_linear | format_use::color_target;
    const auto support = color | format_use::mip_blit;
    if (!detail::color_mip_format(color) || detail::color_mip_format(color | format_use::depth_target) ||
        detail::color_mip_format(format_use::sampled | format_use::color_target))
        return 1;
    texture_desc d;
    d.width = d.height = 16;
    d.mips = 5;
    d.usage = texture_usage::sampled | texture_usage::color_target | texture_usage::copy_src |
              texture_usage::copy_dst;
    if (!detail::can_generate_color_mips(d, support) || detail::can_generate_color_mips(d, color))
        return 2;
    const auto original = d;
    for (const auto dim : {texture_dim::tex2d_array, texture_dim::cube, texture_dim::tex3d}) {
        d.dim = dim;
        if (detail::can_generate_color_mips(d, support))
            return 3;
    }
    d = original;
    d.samples = 4;
    if (detail::can_generate_color_mips(d, support))
        return 4;
    d = original;
    d.usage = texture_usage::sampled | texture_usage::color_target;
    if (detail::can_generate_color_mips(d, support))
        return 5;
    d = original;
    d.mips = 1;
    if (detail::can_generate_color_mips(d, support))
        return 6;
    std::puts("color mip format, usage and dimensions passed");
}
