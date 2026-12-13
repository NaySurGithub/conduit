# PIX 7 continued optimization

This pass is cumulative with the previous PIX 7 archive. It focuses on avoiding useless buffer-copy work and rejecting invalid ranges before reaching native command encoders.

- Empty buffer copies return immediately across the seven backends. In WebGPU, empty and invalid copies no longer end an active render/compute pass as a side effect.
- D3D12, Vulkan and the null backend validate ranges using subtraction instead of potentially overflowing offset + length. D3D12 and Vulkan reject overlapping copies within a buffer; WebGPU rejects self-copies as required by its native copy API. The null backend retains its existing memmove semantics for valid overlapping copies. Other legacy backend nonempty copy behavior is unchanged.
- WebGPU validates ranges against the physical padded allocation and avoids overflow when aligning copy lengths to four bytes. It retains the existing alignment convention for otherwise valid copies.
- Invalid range and overflow regression cases are included in `native_buffer_range_test` and `null_selftest`.

Local CPU/null-backend CMake configuration, build and all 24 CTest tests passed. Native D3D12/Vulkan/Metal/WebGPU/GLES/D3D11 execution and exact clang-format-18 verification were not performed. The zero-copy fast path is a reduction in unnecessary recording/validation, not evidence of a measured FPS increase.
