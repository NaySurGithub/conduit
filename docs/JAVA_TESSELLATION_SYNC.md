# Native tessellation synchronization

Vulkan resource transitions and UAV barriers include tessellation control and
evaluation shader stages when the device enables tessellation. Geometry stages
are included only when enabled. Compute/copy queue filtering still removes
unsupported graphics stages. Descriptor and push-constant visibility exclude
unavailable geometry/tessellation stage flags. This complements the existing
native Vulkan and D3D12 triangle patch graphics-pipeline API.

The CPU/null backend builds and passes all 25 tests, including the existing
patch topology policy test. Native Vulkan compilation and device validation
remain required; the local environment lacks Vulkan compiler dependencies.
