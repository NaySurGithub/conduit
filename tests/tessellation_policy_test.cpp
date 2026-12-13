#include <conduit/types.hpp>

int main() {
    using namespace conduit;
    graphics_pipeline_desc d{};
    if (uses_tessellation(d) || !valid_tessellation(d, 0))
        return 1;
    d.topology = topology::patch_list;
    if (!uses_tessellation(d) || valid_tessellation(d, 32))
        return 2;
    d.tessellation_control = shader_handle{1};
    d.tessellation_evaluation = shader_handle{2};
    d.patch_control_points = 3;
    if (!valid_tessellation(d, 32) || valid_tessellation(d, 0) || valid_tessellation(d, 2))
        return 3;
    d.patch_control_points = 33;
    if (valid_tessellation(d, 32))
        return 4;
    d.patch_control_points = 3;
    d.topology = topology::triangle_list;
    if (valid_tessellation(d, 32))
        return 5;
    return 0;
}
