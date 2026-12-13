# Java shader backend continuation

D3D11 now creates and binds geometry stages, including their constant buffers, SRVs and samplers. Switching to a non-geometry pipeline clears the geometry stage. Eligible D3D11 color targets use GenerateMips and GLES color targets use glGenerateMipmap, with native capability checks and queue/state validation. Unsupported depth and nonfilterable targets are rejected. D3D11 graphics UAV bindings are not implemented; compute UAV handling is unchanged.

## Small native preflight on Windows (PowerShell)

```powershell
cmake -S . -B build/native-check -DCONDUIT_D3D11=ON -DCONDUIT_D3D12=OFF -DCONDUIT_VULKAN=OFF -DCONDUIT_GLES=OFF -DCONDUIT_WEBGPU=OFF -DCONDUIT_METAL=OFF -DCONDUIT_STREAMLINE=OFF -DCONDUIT_BUILD_TESTS=ON
cmake --build build/native-check --config Release --parallel --target d3d11_geometry_gpu_test d3d12_mip_gpu_test
$env:CONDUIT_REQUIRE_NATIVE_GPU = "1"
ctest --test-dir build/native-check -C Release -R "d3d11_(geometry|mip)_gpu_test" --output-on-failure
```

The geometry test checks geometry-stage resource use and switching back to an ordinary pipeline through actual pixel readback. The mip test checks generated color mips. For GLES, configure with the GLES backend enabled and run `gles_mip_gpu_test`; for D3D12, enable that backend and run `d3d12_mip_gpu_test`, which also checks depth. A skipped test does not establish native support.

The CPU/null configuration passed 27/27 tests; native test sources passed syntax checks against the public API. Native backend compilation and GPU execution were not available locally. These changes do not guarantee compatibility with all Java packs or all hardware.
