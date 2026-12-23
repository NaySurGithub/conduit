#pragma once
#include <conduit/types.hpp>
#include <cstdint>
#include <string_view>

namespace conduit::gles {
    constexpr bool supports_native_tessellation(uint32_t version, bool patch_entry, bool web) {
        return !web && version >= 320 && patch_entry;
    }

    constexpr bool clip_space_output(shader_stage stage, bool tessellated) {
        return stage == (tessellated ? shader_stage::tessellation_evaluation : shader_stage::vertex);
    }

    constexpr std::string_view varying_link(shader_stage stage, bool output, bool tessellated) {
        if (!tessellated)
            return (stage == shader_stage::vertex && output) || (stage == shader_stage::fragment && !output) ? "cdt_v"
                                                                                                             : "";
        switch (stage) {
        case shader_stage::vertex:
            return output ? "cdt_vc" : "";
        case shader_stage::tessellation_control:
            return output ? "cdt_ce" : "cdt_vc";
        case shader_stage::tessellation_evaluation:
            return output ? "cdt_ef" : "cdt_ce";
        case shader_stage::fragment:
            return output ? "" : "cdt_ef";
        default:
            return "";
        }
    }
}
