# PIX 6 optimization follow-up

Continues the preceding PIX submission and CI improvements without changing the public rendering API.

* The shader packer snapshots source bytes and transitive include relationships once per invocation, schedules independent reflection and compilation together, accepts `--jobs`, writes caches and packs atomically, and preserves the timestamp of byte-identical output. Sources are expected to remain unchanged during an invocation, as in a normal build.
* The sorted upload batch reuses validated buffer descriptor lookups across adjacent copies with identical handles, while retaining per-copy range validation and ordering.
* Direct3D 12 skips zero-count or zero-instance graphics draws, rejects graphics draws on compute pipelines, and validates indexed ranges against the active native 16-bit or 32-bit index view without overflow.

Validation: the complete CPU/null-backend CMake build and all 23 registered CTest tests passed. Six shader packer unit tests cover source snapshot invalidation, dependency cycles, deterministic output, unchanged timestamps, and scheduling/cache behavior using a mocked compiler. Actual Slang shader compilation and native D3D12 execution were not tested. Clang 18 CI formatting was not available; the local Clang 17 formatting engine was used. The previous Windows archive extraction fixes are retained.
