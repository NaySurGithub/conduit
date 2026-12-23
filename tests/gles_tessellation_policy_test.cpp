#include "gles/tessellation_policy.hpp"

using namespace conduit;
using namespace conduit::gles;

int main() {
    for (uint32_t version : {300u, 310u, 320u})
        for (bool entry : {false, true})
            for (bool web : {false, true})
                if (supports_native_tessellation(version, entry, web) != (version == 320 && entry && !web))
                    return 1;
    const shader_stage stages[] = {shader_stage::vertex, shader_stage::tessellation_control,
                                   shader_stage::tessellation_evaluation, shader_stage::fragment};
    for (shader_stage stage : stages) {
        if (clip_space_output(stage, false) != (stage == shader_stage::vertex))
            return 2;
        if (clip_space_output(stage, true) != (stage == shader_stage::tessellation_evaluation))
            return 3;
    }
    for (size_t i = 0; i < 3; ++i)
        if (varying_link(stages[i], true, true) != varying_link(stages[i + 1], false, true) ||
            varying_link(stages[i], true, true).empty())
            return 4;
    for (size_t i = 1; i < 3; ++i)
        if (varying_link(stages[i], true, true) == varying_link(stages[i], false, true))
            return 5;
    if (varying_link(shader_stage::vertex, true, false) != varying_link(shader_stage::fragment, false, false))
        return 6;
    return 0;
}
