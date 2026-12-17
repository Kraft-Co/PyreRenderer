# Contributing

Thanks for helping. Please keep these rules, which define the project:

- **No third-party code.** No libraries, packages or copied snippets. Write it from the
  specification.
- **GPU calls stay in `src/gfx`.** The rest of the library must not include OpenGL headers
  or use OpenGL types.
- **No platform headers in the library** (`<windows.h>` and friends). Windowing belongs to
  `examples/platform`.
- **Every file is hostile.** Check sizes and offsets before reading or allocating, and add
  a test with a broken file.
- **No warnings** with `/W4` or `-Wall -Wextra`. CI builds with `-DPYRE_WERROR=ON`.
- **Shaders must compile as GLSL 3.30 and GLSL ES 3.00.** Try the web build: it is
  stricter than desktop drivers.

## Before sending a change

```
cmake -B build -DPYRE_WERROR=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The render tests compare against `tests/refs`. If a change is meant to alter the picture,
run `pyre_render_tests --update`, look at the new images and include them.
