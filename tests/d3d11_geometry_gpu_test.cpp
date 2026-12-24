#include <conduit/device.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

using namespace conduit;

int main() {
    const bool strict = std::getenv("CONDUIT_REQUIRE_NATIVE_GPU") != nullptr;
    instance_options io;
    io.validation = true;
    auto inst = create_instance(api::d3d11, io);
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
    if (!dev || !dev->caps().features.geometry_shaders)
        return 1;
    const auto shader = [&](shader_stage stage, std::string_view text) {
        shader_desc sd;
        sd.stage = stage;
        sd.format = shader_format::hlsl;
        sd.code = {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
        return dev->create_shader(sd);
    };
    const auto vs = shader(shader_stage::vertex, R"(
struct V { float4 p : SV_Position; float4 color : TEXCOORD0; };
V main(uint id : SV_VertexID) {
    float2 p[3] = {float2(-0.8,-0.5),float2(-0.2,-0.5),float2(-0.5,0.5)};
    V v; v.p = float4(p[id], 0.5, 1); v.color = float4(1,0,0,1); return v;
})");
    const auto gs = shader(shader_stage::geometry, R"(
cbuffer Params : register(b0, space0) { float4 tint; };
struct V { float4 p : SV_Position; float4 color : TEXCOORD0; };
[maxvertexcount(3)]
void main(triangle V input[3], inout TriangleStream<V> stream) {
    for (int i = 0; i < 3; ++i) { V v = input[i]; v.p.x += 1.0; v.color = tint; stream.Append(v); }
    stream.RestartStrip();
})");
    const auto fs = shader(shader_stage::fragment, R"(
float4 main(float4 p : SV_Position, float4 color : TEXCOORD0) : SV_Target { return color; }
)");
    const bind_layout_entry entry{0, binding_type::uniform_buffer, shader_stage::geometry};
    const auto binding = dev->create_bind_layout({std::span(&entry, 1)});
    pipeline_layout_desc ld;
    ld.sets[0] = binding;
    const auto layout = dev->create_pipeline_layout(ld);
    graphics_pipeline_desc pd;
    pd.vertex = vs;
    pd.geometry = gs;
    pd.fragment = fs;
    pd.layout = layout;
    pd.color_count = 1;
    pd.color_formats[0] = format::rgba8_unorm;
    pd.raster.cull = cull_mode::none;
    const auto withGeometry = dev->create_graphics_pipeline(pd);
    pd.geometry = {};
    const auto withoutGeometry = dev->create_graphics_pipeline(pd);
    if (!vs || !gs || !fs || !binding || !layout || !withGeometry || !withoutGeometry)
        return 2;
    buffer_desc bd;
    bd.size = 256;
    bd.usage = buffer_usage::uniform;
    bd.memory = memory_class::upload;
    const auto uniforms = dev->create_buffer(bd);
    const std::array<float, 4> green{0, 1, 0, 1};
    if (!uniforms || !dev->map(uniforms))
        return 3;
    std::memcpy(dev->map(uniforms), green.data(), sizeof(green));
    dev->flush(uniforms, 0, sizeof(green));
    bind_group_entry ge;
    ge.buffer = {uniforms, 0, sizeof(green)};
    const auto group = dev->create_bind_group({binding, std::span(&ge, 1)});
    constexpr uint32_t size = 64;
    texture_desc td;
    td.width = td.height = size;
    td.format = format::rgba8_unorm;
    td.usage = texture_usage::color_target | texture_usage::copy_src;
    const auto target = dev->create_texture(td);
    const uint32_t align = std::max(1u, dev->caps().limits.copy_row_pitch_alignment);
    const uint32_t pitch = (size * 4 + align - 1) / align * align;
    bd.size = pitch * size;
    bd.usage = buffer_usage::copy_dst;
    bd.memory = memory_class::readback;
    const auto readback = dev->create_buffer(bd);
    if (!target || !readback || !group)
        return 4;
    dev->begin_frame();
    auto* list = dev->acquire_command_list(queue_type::graphics);
    if (!list)
        return 5;
    list->barrier(texture_barrier{target, state::undefined, state::color_target, {}});
    list->barrier(buffer_barrier{uniforms, state::undefined, state::uniform_buffer});
    rendering_desc rd;
    rd.color_count = 1;
    rd.colors[0].texture = target;
    rd.colors[0].load = load_op::clear;
    list->begin_rendering(rd);
    list->set_viewport({0, 0, size, size});
    list->set_scissor({0, 0, size, size});
    list->set_bind_group(0, group);
    list->set_pipeline(withGeometry);
    list->draw(3, 1, 0, 0);
    list->set_pipeline(withoutGeometry);
    list->draw(3, 1, 0, 0);
    list->end_rendering();
    list->barrier(texture_barrier{target, state::color_target, state::copy_src, {}});
    buffer_texture_copy copy;
    copy.width = copy.height = size;
    copy.buffer_row_pitch = pitch;
    list->copy_texture_to_buffer(readback, target, std::span(&copy, 1));
    dev->submit(queue_type::graphics, list);
    dev->end_frame();
    dev->wait_idle();
    dev->invalidate(readback, 0, pitch * size);
    const auto* data = dev->map(readback);
    if (!data)
        return 6;
    const auto* left = data + pitch * 32 + 16 * 4;
    const auto* right = data + pitch * 32 + 48 * 4;
    if (left[0] < 240 || left[1] > 10 || right[0] > 10 || right[1] < 240) {
        std::fprintf(stderr, "geometry stage or stage switch failed: L=%u,%u R=%u,%u\n", left[0], left[1], right[0],
                     right[1]);
        return 7;
    }
    const auto before = dev->stats().live_bind_groups;
    constexpr uint32_t frames = 12, per_frame = 4;
    for (uint32_t i = 0; i < frames; i++) {
        dev->begin_frame();
        for (uint32_t j = 0; j < per_frame; j++)
            if (!dev->create_bind_group({binding, std::span(&ge, 1), true}))
                return 8;
        dev->end_frame();
    }
    if (dev->stats().live_bind_groups > before + 4 * per_frame) {
        std::fprintf(stderr, "per-frame bind groups pile up: %u live, %u before\n", dev->stats().live_bind_groups,
                     before);
        return 9;
    }
    std::puts("D3D11 geometry stage, uniform binding and pipeline switch readback passed");
}
