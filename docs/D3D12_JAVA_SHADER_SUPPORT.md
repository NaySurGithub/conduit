# Direct3D 12 geometry and mip generation

Geometry stages are now accepted by graphics PSOs and included in pipeline cache identity and async bytecode ownership. The synchronous pipeline path retains patch topology.

`generate_mips` supports sampled, render-target-capable, noninteger color textures and sampled non-stencil depth textures. It requires the graphics queue, a live frame, single-layer single-sample 2D texture, and copy source/destination usage. Like the Vulkan API path, it expects the texture in copy-destination state and leaves it there. Each output transitions directly to the next source. Completed sources stay readable until a final batch restores the chain. The mip root signature, shader bytecode and format-specific PSOs are cached. D3DCompiler is dynamically loaded on desktop, and imported for UWP. Unsupported format/compiler configurations are not advertised as mip-capable.

The optional `generate_sampled_mips` path takes the tracked initial state for the entire texture. Each level transitions to its next use and the chain finishes in shader-read state. The odd-size readback cases exercise this path. The original `generate_mips` entry point retains the copy-destination contract.

## Windows validation

Build the paired source trees together. The new batch method on Conduit command lists requires rebuilding existing Conduit binaries. Perlin still accepts earlier headers and falls back to individual storage barriers when built with them.

Run these commands in PowerShell from the Conduit root with the Windows SDK and Vulkan dependencies available.

```powershell
cmake -S . -B build/native -DCONDUIT_BUILD_TESTS=ON -DCONDUIT_D3D12=ON -DCONDUIT_VULKAN=ON -DCONDUIT_WEBGPU=OFF -DCONDUIT_GLES=OFF -DCONDUIT_STREAMLINE=OFF
cmake --build build/native --config Release --target d3d12_mip_gpu_test
$env:CONDUIT_REQUIRE_NATIVE_GPU = "1"
ctest --test-dir build/native -C Release -R "^(d3d12|vulkan)_mip_gpu_test$" --no-tests=error --output-on-failure
```

Both backends use the same readback executable. It checks a square RGBA8 texture and a 127 by 35 chain with a one-pixel tail. It also checks D32 depth on D3D12 and on Vulkan when supported, plus packed R11G11B10 color when advertised. The strict flag fails on missing adapters. Native readback does not require Slang.
