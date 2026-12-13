# Native OpenGL ES tessellation and render/readback preflight

OpenGL ES 3.2 contexts with a loaded glPatchParameteri entry and nonzero
GL_MAX_PATCH_VERTICES can now report native tessellation. The backend creates
and links four graphics stages, includes both tessellation shader handles in
its program cache, invalidates cached programs when either shader is removed,
and tracks patch size independently of the linked program. The SPIR-V
translator uses separate varying-link names for VS/TC, TC/TE, and TE/FS and
converts clip space at the final position-writing stage. Unsupported geometry
stages and incomplete/invalid tessellation configurations are rejected.
WebGL and older GLES contexts remain excluded. Native Vulkan and D3D12
pipelines also reject invalid graphics stage handles.

The optional CTest target `tessellation_gpu_test` compiles four original test
shaders with glslangValidator (available with the Vulkan SDK) independently of
Slang. It draws 3-, 4-, then 3-control-point input patches, sharing the same
shader modules, and reads back the expected red, green, and black pixels.
Use a normal Conduit build directory with tests and the desired Vulkan/GLES
backend enabled. If glslangValidator isn't detected, set
`CONDUIT_GLSLANG_VALIDATOR` to its absolute executable path at configure time.

```powershell
cmake --build build --config Release --target tessellation_gpu_test --parallel
$env:CONDUIT_REQUIRE_NATIVE_GPU = "1"
ctest --test-dir build -C Release -R tessellation_gpu_ --output-on-failure
Remove-Item Env:CONDUIT_REQUIRE_NATIVE_GPU
```

Strict mode fails rather than skipping if a tessellation-capable native device
is unavailable. For Vulkan only, select `-R tessellation_gpu_vulkan`.

Validation in the editing environment: all 26 CPU/null-backend tests passed;
the new render test passed C++ syntax checking. Independent Mesa GLES 3.2
software rendering of the original test geometry verified the expected pixel
colors and patch-size switching, but did not exercise Conduit's SPIR-V
translation or device integration. The full native backend test is still
required. Native GPU builds and exact clang-format-18 verification were not
available here.
