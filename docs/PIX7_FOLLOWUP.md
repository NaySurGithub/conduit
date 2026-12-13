# PIX 7 follow-up

The Perlin capture is dominated by solid and cutout terrain, rather than compute dispatch. This Conduit update focuses on eliminating empty native commands and preventing invalid native submission state while preserving the previous upload and batching optimizations.

- Vulkan: zero vertex/index/instance counts and zero dispatch dimensions no longer emit native work. Validate vertex and index buffer usage, offsets and index alignment; keep the index capacity in 64 bits (Vulkan does not have the D3D12 32-bit view size restriction). Validate direct indexed ranges and indirect dispatch argument ranges before recording. Invalidate a rejected pipeline selection; do not draw using an incompatible compute/graphics pipeline. Skip dispatches on pending pipelines consistently with draw behavior.
- D3D12: avoid reusing a cached pipeline across incompatible render/compute contexts; skip dispatches with a zero dimension.
- Shared native buffer range helper: preserve the D3D12 UINT32_MAX view restriction while allowing legitimate large Vulkan bindings, and avoid arithmetic overflow. Tests include buffers larger than 4 GiB and a near-UINT32_MAX first index.

CPU/null-backend Release build succeeded; CTest passed all 24 tests. No native D3D12/Vulkan GPU execution, exact clang-format-18 check, or hardware timing comparison was possible here. Invalid native arguments are now rejected more strictly. These changes are not a measured FPS gain. The shader math changes are in Perlin, not Conduit.
