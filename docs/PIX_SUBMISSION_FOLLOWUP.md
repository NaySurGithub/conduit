# Submission and CI follow-up

Windows Slang and DXC ZIP extraction now uses CMake instead of relying on unzip being present in Git Bash. C++ source formatting was applied using the available Clang 17 formatting engine, including all files cited by the clang-format-18 CI failure. Exact Clang 18 verification remains outstanding.

Eligible nonoverlapping upload copies are sorted and coalesced; the recorded copy count is exposed for diagnostics. D3D12 caches dispatch and indexed command signatures separately and validates buffer ranges and pipeline state before native submission. Regression coverage includes native buffer range checks and reordered uploads.

Verification: CPU-only CMake configuration, native range standalone test, WebGPU rectangle and WGSL policy tests, and syntax checks for submission.cpp and submission_test.cpp passed. The full build was interrupted by the execution limit, so linked upload tests and full CTest results remain unverified. Windows and real GPU testing must be performed on target hardware.
