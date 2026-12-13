# Direct3D 12 geometry and mip generation

Geometry stages are now accepted by graphics PSOs and included in pipeline cache identity and async bytecode ownership. The synchronous pipeline path retains patch topology.

`generate_mips` supports sampled, render-target-capable, noninteger color textures and sampled non-stencil depth textures. It requires the graphics queue, a live frame, single-layer single-sample 2D texture, and copy source/destination usage. Like the Vulkan API path, it expects the texture in copy-destination state and leaves it there. Only the source subresource is made shader-readable; only the destination subresource is made renderable. The mip root signature, shader bytecode and format-specific PSOs are cached. D3DCompiler is dynamically loaded on desktop, and imported for UWP. Unsupported format/compiler configurations are not advertised as mip-capable.

## Windows validation

Configure Conduit with D3D12 and tests enabled. Build the `d3d12_mip_gpu_test` target, then run `ctest --test-dir <build-directory> -C Release -R d3d12_mip_gpu_test --output-on-failure`. Set `CONDUIT_REQUIRE_NATIVE_GPU=1` to fail instead of skipping when no usable GPU exists. The test clears a color and depth texture, builds four mips, reads the 1x1 levels, and compares their values. It does not depend on Slang test shaders.

Local verification: all 26 CPU/null-backend tests passed and the new native test was syntax-checked against the public RHI headers. D3D12 native code and readback remain unverified on Windows hardware. Full Java shader compatibility requires the paired Perlin changes and native pack tests. No measured FPS claim.
