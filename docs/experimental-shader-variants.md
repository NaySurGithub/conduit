# Optional shader variants

The shader packer supports `--optional-variant` using the same variant descriptor syntax as `--variant`. Optional variants can be skipped for a target when compilation or reflection fails, with a warning. Incomplete optional stage sets are omitted rather than published as a usable graphics program. Mandatory variant failures remain fatal. Perlin uses this feature to build experimental software ray shaders without making the normal renderer dependent on their availability. It checks shader handles at runtime and falls back to Vibrant Visuals if the required variants are missing.

The seven Python shader variant tests cover optional compile/reflection failures, complete stage sets and mandatory failure behavior. Native shader compiler and GPU execution were not tested in this change. This does not add tessellation support to Conduit.
