#include <conduit/device.hpp>
#include "webgpu/webgpu_internal.hpp"
#include <cstdio>
#include <cstring>

using namespace conduit;

int main() {
    auto instance = create_instance(api::webgpu, {});
    if (!instance)
        return 77;
    for (const auto& adapter : instance->adapters()) {
        if (!adapter.usable)
            continue;
        device_options options{};
        options.adapter_index = adapter.index;
        auto dev = instance->create_device(options);
        if (!dev)
            continue;
        // An error object must never escape as a usable layout handle.
        pipeline_layout_desc invalid{};
        invalid.push_constant_bytes = 112;
        invalid.push_constant_stages = shader_stage::compute;
        if (dev->caps().limits.max_push_constant_bytes != 0 || dev->create_pipeline_layout(invalid))
            return 1;
        const char bad[] = "var<uniform> push_0: vec4<f32>; @compute @workgroup_size(1) fn main() {}";
        shader_desc bad_desc{};
        bad_desc.format = shader_format::wgsl;
        bad_desc.stage = shader_stage::compute;
        bad_desc.code = std::span(reinterpret_cast<const uint8_t*>(bad), sizeof(bad) - 1);
        bad_desc.entry = "main";
        bad_desc.name = "unbound uniform regression";
        if (dev->create_shader(bad_desc))
            return 10;
        const auto layout = dev->create_bind_layout({});
        if (!layout)
            return 2;
        pipeline_layout_desc valid{};
        valid.sets[0] = layout;
        const auto pipeline_layout = dev->create_pipeline_layout(valid);
        if (!pipeline_layout)
            return 3;
        bind_group_desc group{};
        group.layout = layout;
        const auto persistent = dev->create_bind_group(group);
        if (!persistent)
            return 4;
        const auto baseline = dev->stats().live_bind_groups;
        for (unsigned f = 0; f < 5; ++f) {
            dev->begin_frame();
            if (dev->stats().live_bind_groups != baseline)
                return 5;
            group.per_frame = true;
            for (unsigned i = 0; i < 64; ++i)
                if (!dev->create_bind_group(group))
                    return 6;
            const auto early = dev->create_bind_group(group);
            if (!early)
                return 7;
            dev->destroy(early);
            if (dev->stats().live_bind_groups != baseline + 64)
                return 8;
            dev->end_frame();
        }
        dev->begin_frame();
        if (dev->stats().live_bind_groups != baseline)
            return 9;
        dev->end_frame();
        dev->destroy(persistent);
        dev->destroy(pipeline_layout);
        dev->destroy(layout);
        auto& native = static_cast<webgpu::webgpu_device&>(*dev);
        const auto surface = native.create_surface_texture(format::rgba8_unorm, 4, 4, true);
        bind_layout_entry entry{};
        entry.type = binding_type::sampled_texture;
        entry.stages = shader_stage::fragment;
        bind_layout_desc surface_layout_desc{};
        surface_layout_desc.entries = std::span(&entry, 1);
        const auto surface_layout = dev->create_bind_layout(surface_layout_desc);
        bind_group_entry binding{};
        binding.texture.texture = surface;
        bind_group_desc surface_group_desc{};
        surface_group_desc.layout = surface_layout;
        surface_group_desc.entries = std::span(&binding, 1);
        const auto surface_group = dev->create_bind_group(surface_group_desc);
        WGPUBindGroupLayoutEntry ne{};
        ne.visibility = WGPUShaderStage_Fragment;
        ne.texture.sampleType = WGPUTextureSampleType_Float;
        ne.texture.viewDimension = WGPUTextureViewDimension_2D;
        WGPUBindGroupLayoutDescriptor nld{};
        nld.entryCount = 1;
        nld.entries = &ne;
        webgpu::native_set ns;
        ns.layout = webgpu::owned<WGPUBindGroupLayout>(wgpuDeviceCreateBindGroupLayout(native.dev(), &nld));
        ns.entries.push_back({entry, false, false});
        WGPUTextureDescriptor td{};
        td.dimension = WGPUTextureDimension_2D;
        td.size = {4, 4, 1};
        td.format = WGPUTextureFormat_RGBA8Unorm;
        td.mipLevelCount = td.sampleCount = 1;
        td.usage = WGPUTextureUsage_TextureBinding;
        native.set_surface_texture(surface, wgpuDeviceCreateTexture(native.dev(), &td));
        auto first = native.native_group_for(surface_group, ns);
        if (!first)
            return 11;
        wgpuBindGroupAddRef(first);
        native.set_surface_texture(surface, wgpuDeviceCreateTexture(native.dev(), &td));
        auto second = native.native_group_for(surface_group, ns);
        const bool refreshed = second && second != first;
        wgpuBindGroupRelease(first);
        if (!refreshed)
            return 12;
        native.set_surface_texture(surface, nullptr);
        if (native.native_group_for(surface_group, ns))
            return 13;
        dev->destroy(surface_group);
        dev->destroy(surface_layout);
        dev->destroy(surface);
        dev->wait_idle();
        std::puts("WebGPU: unsupported push layouts rejected; transient groups reclaimed");
        return 0;
    }
    return 77;
}
