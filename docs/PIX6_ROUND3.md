# PIX6 follow-up: safe buffer fills and staging reuse

Cumulative with the previous two PIX6 rounds, including their build and CI fixes.

- All seven backends share a range policy for filling 32-bit words. Explicit misaligned or out-of-bounds ranges are rejected before recording a native operation. Zero size and `UINT64_MAX` request the complete words remaining in the logical buffer; trailing partial words are untouched. An empty resolved range is a no-op. Fill destinations must have copy-destination usage. WebGPU continues to support zero fills only.
- D3D12 keeps separate zero and nonzero upload patterns and retains replaced staging allocations until command-list retirement. This avoids unnecessary host writes and replacement churn when alternating patterns.
- D3D11, GLES and the null backend reuse bounded CPU staging for repeated word patterns; large one-off fills use temporary storage rather than increasing persistent memory indefinitely. Null zero fills use memset.
- D3D12 indexed indirect operations reject incompatible compute pipelines before recording.
- The new `fill_policy_test` checks randomized pattern reuse, boundaries, alignment, and preservation of surrounding bytes through the null backend.

A fresh Release CMake build with native graphics backends disabled completed successfully; all 24 registered CTest tests passed (9.16 seconds test execution). Native D3D12, D3D11, Vulkan, Metal, GLES and WebGPU compilation and runtime behavior still require platform testing. Formatting was checked with clangd 17; the exact CI Clang 18 check is not available here.

The change deliberately removes reliance on previously inconsistent truncation/clamping of invalid explicit fills. Callers with arbitrary byte lengths should use a byte upload/copy or pad a separate fill source to a full word (as done by Perlin's Java shader pack path).
