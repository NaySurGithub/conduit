#include <conduit/device.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

using namespace conduit;

namespace {
    shader_handle load(device& dev, const std::filesystem::path& path, shader_stage stage) {
        std::ifstream file(path, std::ios::binary);
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        shader_desc desc;
        desc.stage = stage;
        desc.format = shader_format::spirv;
        desc.code = bytes;
        desc.entry = "main";
        return dev.create_shader(desc);
    }

    bool ready(device& dev, pipeline_handle handle) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (dev.get_pipeline_status(handle) == pipeline_status::pending &&
               std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return dev.get_pipeline_status(handle) == pipeline_status::ready;
    }
}

int main(int argc, char** argv) {
    if (argc != 3)
        return 2;
    const bool strict = std::getenv("CONDUIT_REQUIRE_NATIVE_GPU") != nullptr;
    const std::filesystem::path dir = argv[1];
    const api backend = api_from_id(argv[2]);
    instance_options io;
    io.validation = true;
    auto instance = create_instance(backend, io);
    if (!instance || instance->adapters().empty())
        return strict ? 1 : 77;
    device_options opts;
    opts.validation = true;
    opts.async_pipelines = true;
    bool adapter = false;
    for (const auto& a : instance->adapters()) {
        if (a.usable) {
            opts.adapter_index = a.index;
            adapter = true;
            break;
        }
    }
    if (!adapter)
        return strict ? 1 : 77;
    auto dev = instance->create_device(opts);
    if (!dev)
        return 1;
    if (!dev->caps().features.tessellation_shaders || dev->caps().limits.max_patch_control_points < 4) {
        std::puts("native tessellation unavailable");
        return strict ? 1 : 77;
    }
    const auto vs = load(*dev, dir / "patch.vert.spv", shader_stage::vertex);
    const auto tc = load(*dev, dir / "patch.tesc.spv", shader_stage::tessellation_control);
    const auto te = load(*dev, dir / "patch.tese.spv", shader_stage::tessellation_evaluation);
    const auto fs = load(*dev, dir / "patch.frag.spv", shader_stage::fragment);
    const auto layout = dev->create_pipeline_layout({});
    if (!vs || !tc || !te || !fs || !layout)
        return 3;
    graphics_pipeline_desc desc;
    desc.vertex = vs;
    desc.fragment = fs;
    desc.tessellation_control = tc;
    desc.tessellation_evaluation = te;
    desc.layout = layout;
    desc.topology = topology::patch_list;
    desc.patch_control_points = 3;
    desc.color_formats[0] = format::rgba8_unorm;
    desc.color_count = 1;
    desc.raster.cull = cull_mode::none;
    desc.streams[0] = {8, vertex_step::vertex};
    desc.stream_count = 1;
    desc.attributes[0] = {0, 0, format::rg32_float, 0};
    desc.attribute_count = 1;
    desc.name = "three point input";
    const auto three = dev->create_graphics_pipeline(desc);
    desc.patch_control_points = 4;
    desc.name = "four point input";
    const auto four = dev->create_graphics_pipeline(desc);
    if (!ready(*dev, three) || !ready(*dev, four)) {
        std::fprintf(stderr, "pipeline creation: %s\n", dev->debug_report().c_str());
        return 4;
    }
    constexpr uint32_t extent = 64;
    texture_desc td;
    td.width = td.height = extent;
    td.format = format::rgba8_unorm;
    td.usage = texture_usage::color_target | texture_usage::copy_src;
    const auto target = dev->create_texture(td);
    const uint64_t alignment = std::max<uint64_t>(1, dev->caps().limits.copy_row_pitch_alignment);
    const uint64_t pitch = ((extent * 4 + alignment - 1) / alignment) * alignment;
    buffer_desc bd;
    bd.size = pitch * extent;
    bd.memory = memory_class::readback;
    bd.usage = buffer_usage::copy_dst;
    const auto readback = dev->create_buffer(bd);
    constexpr float positions[] = {-0.35f, -0.35f, 0.35f, -0.35f, 0.0f, 0.35f, 0.0f, 0.0f};
    bd.size = sizeof(positions);
    bd.memory = memory_class::upload;
    bd.usage = buffer_usage::vertex;
    const auto vertices = dev->create_buffer(bd);
    if (!target || !readback || !vertices || !dev->map(vertices))
        return 5;
    std::memcpy(dev->map(vertices), positions, sizeof(positions));
    dev->flush(vertices, 0, sizeof(positions));
    dev->begin_frame();
    auto* list = dev->acquire_command_list(queue_type::graphics);
    if (!list)
        return 6;
    list->barrier(texture_barrier{target, state::undefined, state::color_target, {}});
    list->barrier(buffer_barrier{vertices, state::undefined, state::vertex_buffer});
    rendering_desc rd;
    rd.colors[0].texture = target;
    rd.colors[0].load = load_op::clear;
    rd.color_count = 1;
    list->begin_rendering(rd);
    list->set_viewport({0, 0, extent, extent});
    list->set_scissor({0, 0, extent, extent});
    list->set_vertex_buffer(0, vertices);
    // Switching between two pipelines sharing the same shader modules must not
    // reuse the wrong input-patch count, even when their GL program is shared.
    list->set_pipeline(three);
    list->draw(3, 1, 0, 0);
    list->set_pipeline(four);
    list->draw(4, 1, 0, 0);
    list->set_pipeline(three);
    list->draw(3, 1, 0, 0);
    list->end_rendering();
    list->barrier(texture_barrier{target, state::color_target, state::copy_src, {}});
    buffer_texture_copy region;
    region.width = region.height = extent;
    region.buffer_row_pitch = static_cast<uint32_t>(pitch);
    list->copy_texture_to_buffer(readback, target, std::span(&region, 1));
    dev->submit(queue_type::graphics, list);
    dev->end_frame();
    dev->wait_idle();
    dev->invalidate(readback, 0, pitch * extent);
    const auto* bytes = dev->map(readback);
    if (!bytes)
        return 7;
    const auto pixel = [&](uint32_t x, uint32_t y) { return bytes + pitch * y + 4 * x; };
    const auto* left = pixel(16, 32);
    const auto* right = pixel(48, 32);
    const auto* middle = pixel(32, 32);
    const bool match = left[0] > 240 && left[1] < 10 && right[0] < 10 && right[1] > 240 &&
                       middle[0] < 10 && middle[1] < 10;
    const auto report = dev->debug_report();
    if (!match || !report.empty()) {
        std::fprintf(stderr, "unexpected patch colors L=%u,%u R=%u,%u C=%u,%u\n%s", left[0], left[1],
                     right[0], right[1], middle[0], middle[1], report.c_str());
        return 8;
    }
    std::puts("native tessellation render/readback passed");
    return 0;
}
