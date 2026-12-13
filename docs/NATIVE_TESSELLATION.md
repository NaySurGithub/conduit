# Native tessellation pipeline groundwork

`graphics_pipeline_desc` can now specify `topology::patch_list`, a native
`tessellation_control` shader, a native `tessellation_evaluation` shader, and
`patch_control_points`. The device advertises `tessellation_shaders` and the
maximum patch size. Callers must provide native bytecode and a matching vertex
layout and patch index buffer; this API does not translate GLSL shader packs.
Both stage handles and a valid patch count are required.

Vulkan enables the supported physical feature and sets patch input assembly and
tessellation state, retaining shader modules across asynchronous pipeline builds.
D3D12 includes hull/domain bytecode in pipeline creation, asynchronous lifetime,
pipeline cache identity and patch input-assembler topology. The other backends
explicitly reject tessellated pipelines rather than silently accepting them.
Existing ordinary pipelines use the unchanged default descriptor values.

The existing `ray_tracing` capability indicates adapter support only; this
change does not expose acceleration structures, ray dispatch or native ray
queries. Perlin continues to use portable software tracing.

CPU/null build and all 25 tests passed, including the new tessellation policy
case. Native D3D12/Vulkan compilation and rendering, Slang, and exact Clang 18
format checks were not available. Treat these native paths as experimental and
validate on a test branch before enabling the feature for shipped shader packs.
