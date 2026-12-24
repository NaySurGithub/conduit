#include <conduit/device.hpp>
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace conduit;

static bool check(device& dev, format fmt, bool depth, uint32_t width = 8, uint32_t height = 8, bool direct = false) {
    if (!has(dev.caps().format_support(fmt), format_use::mip_blit))
        return false;
    texture_desc td;
    td.width = width;
    td.height = height;
    td.mips = std::bit_width(std::max(width, height));
    const uint32_t last = td.mips - 1;
    td.format = fmt;
    const auto target_state = depth ? state::depth_write : state::color_target;
    td.usage = texture_usage::sampled | texture_usage::copy_src | texture_usage::copy_dst |
               (depth ? texture_usage::depth_target : texture_usage::color_target);
    const auto tex = dev.create_texture(td);
    const uint32_t pitch = std::max(256u, dev.caps().limits.copy_row_pitch_alignment);
    buffer_desc bd;
    bd.size = pitch;
    bd.memory = memory_class::readback;
    bd.usage = buffer_usage::copy_dst;
    const auto readback = dev.create_buffer(bd);
    if (!tex || !readback)
        return false;
    texture_handle scene_depth{};
    if (direct && depth) {
        auto scene = td;
        scene.mips = 1;
        scene_depth = dev.create_texture(scene);
        if (!scene_depth) {
            dev.destroy(tex);
            dev.destroy(readback);
            return false;
        }
    }
    dev.begin_frame();
    auto* list = dev.acquire_command_list(queue_type::graphics);
    if (!list)
        return false;
    list->barrier(texture_barrier{tex, state::undefined, state::copy_dst, {}});
    list->barrier(texture_barrier{tex, state::copy_dst, target_state, {0, 1, 0, 1}});
    rendering_desc rd;
    if (depth) {
        rd.depth.texture = tex;
        rd.depth.load = load_op::clear;
        rd.depth.clear_depth = 0.375f;
    } else {
        rd.color_count = 1;
        rd.colors[0].texture = tex;
        rd.colors[0].load = load_op::clear;
        rd.colors[0].clear = {0.25f, 0.5f, 0.75f, 1.0f};
    }
    bool generated = true;
    if (direct) {
        // Populate cached views with different contents so stale levels fail readback.
        auto first = rd;
        first.depth.clear_depth = 0.875f;
        first.colors[0].clear = {1.0f, 0.0f, 0.0f, 1.0f};
        list->begin_rendering(first);
        list->end_rendering();
        list->barrier(texture_barrier{tex, state::copy_dst, target_state, {1, last, 0, 1}});
        generated = list->generate_sampled_mips(tex, target_state);
        if (generated)
            list->barrier(texture_barrier{tex, state::shader_read, target_state, {}});
    }
    if (generated) {
        if (scene_depth) {
            list->barrier(texture_barrier{scene_depth, state::undefined, target_state, {}});
            rd.depth.texture = scene_depth;
        }
        list->begin_rendering(rd);
        list->end_rendering();
        if (scene_depth) {
            // Match a full-resolution Java depth snapshot before rebuilding its mip chain.
            list->barrier(texture_barrier{scene_depth, target_state, state::copy_src, {}});
            list->barrier(texture_barrier{tex, target_state, state::copy_dst, {0, 1, 0, 1}});
            texture_copy region{};
            region.width = width;
            region.height = height;
            list->copy_texture(tex, scene_depth, std::span(&region, 1));
            list->barrier(texture_barrier{tex, state::copy_dst, target_state, {0, 1, 0, 1}});
        }
        if (!direct)
            list->barrier(texture_barrier{tex, target_state, state::copy_dst, {0, 1, 0, 1}});
        generated = direct ? list->generate_sampled_mips(tex, target_state) : list->generate_mips(tex);
    }
    if (generated) {
        list->barrier(
            texture_barrier{tex, direct ? state::shader_read : state::copy_dst, state::copy_src, {last, 1, 0, 1}});
        buffer_texture_copy copy;
        copy.mip = last;
        copy.width = copy.height = 1;
        copy.buffer_row_pitch = pitch;
        list->copy_texture_to_buffer(readback, tex, std::span(&copy, 1));
    }
    dev.submit(queue_type::graphics, list);
    dev.end_frame();
    dev.wait_idle();
    dev.invalidate(readback, 0, pitch);
    const auto* bytes = dev.map(readback);
    bool ok = false;
    if (generated && bytes) {
        if (depth) {
            float value;
            std::memcpy(&value, bytes, sizeof(value));
            ok = std::abs(value - 0.375f) < 0.0001f;
        } else if (fmt == format::r11g11b10_float) {
            uint32_t value;
            std::memcpy(&value, bytes, sizeof(value));
            ok = value == (0x340u | 0x380u << 11 | 0x1D0u << 22);
        } else {
            ok = std::abs(int(bytes[0]) - 64) <= 1 && std::abs(int(bytes[1]) - 128) <= 1 &&
                 std::abs(int(bytes[2]) - 191) <= 1 && bytes[3] == 255;
        }
    }
    if (scene_depth)
        dev.destroy(scene_depth);
    dev.destroy(tex);
    dev.destroy(readback);
    return ok;
}
int main(int argc, char** argv) {
    const bool strict = std::getenv("CONDUIT_REQUIRE_NATIVE_GPU") != nullptr;
    instance_options io;
    io.validation = true;
    const api backend = argc > 1 ? api_from_id(argv[1]) : api::d3d12;
    auto inst = create_instance(backend, io);
    if (!inst)
        return strict ? 1 : 77;
    device_options opts;
    opts.validation = true;
    bool found = false;
    for (const auto& a : inst->adapters()) {
        if (a.usable) {
            opts.adapter_index = a.index;
            found = true;
            break;
        }
    }
    if (!found)
        return strict ? 1 : 77;
    auto dev = inst->create_device(opts);
    const bool windows_backend = backend == api::vulkan || backend == api::d3d12;
    const auto supported = [&](format fmt) {
        return dev && has(dev->caps().format_support(fmt), format_use::mip_blit);
    };
    const bool test_depth = backend == api::d3d12 || (backend == api::vulkan && supported(format::d32_float));
    const bool test_packed = backend == api::metal || (windows_backend && supported(format::r11g11b10_float));
    if (!dev || !check(*dev, format::rgba8_unorm, false) ||
        (windows_backend && !check(*dev, format::rgba8_unorm, false, 127, 35, true)) ||
        (test_depth &&
         (!check(*dev, format::d32_float, true) || !check(*dev, format::d32_float, true, 33, 17, true))) ||
        (test_packed && !check(*dev, format::r11g11b10_float, false))) {
        std::fprintf(stderr, "Native mip generation/readback failed: %s\n",
                     dev ? dev->debug_report().c_str() : "no device");
        return 1;
    }
    std::puts(test_depth ? "Color and depth mip generation/readback passed" : "Color mip generation/readback passed");
}
