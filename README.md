# Pyre Renderer

A small 3D rendering library in C++20 that you add to your own app or engine. It draws
glTF and OBJ scenes with physically based materials on OpenGL 3.3, and runs in a browser
on WebGL 2 from the same code.

No third-party code at all: the OpenGL loader, the math, the JSON, glTF, OBJ, PNG, JPEG,
HDR and DEFLATE readers are all part of the library.

![A neon street at night, lit by hundreds of coloured lights](docs/screenshots/showcase_neon.png)

| | |
|---|---|
| ![Chrome, gold, copper, ceramic and lacquer knots on a glossy floor](docs/screenshots/showcase_knots.png) | ![A field of glowing lanterns at dusk](docs/screenshots/showcase_lanterns.png) |
| ![Courtyard with sun shadows and 256 point lights](docs/screenshots/courtyard.png) | ![Sun, spot and point light shadows](docs/screenshots/shadows.png) |

| | |
|---|---|
| ![Grid of metallic and rough spheres](docs/screenshots/materials.png) | ![Model viewer showing a bronze lantern](docs/screenshots/viewer.png) |
| ![The courtyard running in a web browser](docs/screenshots/web.png) | |

## Features

- glTF 2.0 (`.gltf`, `.glb`) and OBJ/MTL loading
- Metallic/roughness PBR: base colour, normal, metallic-roughness, occlusion and emissive maps
- Directional, point and spot lights; clustered forward shading for hundreds of lights
- Image based lighting from `.hdr` environment maps, with a skybox
- Cascaded sun shadows, spot and point light shadows, filtered edges
- Floating point pipeline: auto exposure, bloom, ACES tone mapping, FXAA
- Handles instead of pointers, no exceptions out of the public API, errors through a log callback
- Parsers and decoders that check every size and offset in the file

## Performance

Measured on a laptop RTX 3060 (Windows 11, 1920x1080, vsync off), courtyard scene with
sun shadows:

| Point lights | Frame time |
|---|---|
| 0 | 2.1 ms |
| 256 | 2.7 ms |
| 1024 | 5.1 ms |

Run it yourself with `sponza --benchmark 600 --size 1920x1080 --lights 256`.

## Build

You need CMake 3.20 or later and a C++20 compiler.

### Windows

Visual Studio 2022 or later.

```
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release
build\examples\Release\viewer.exe
```

### Linux

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

The library and the unit tests build on Linux; the example windows are only written for
Windows and the web so far, so on Linux the examples print a message and the render tests
report "skipped". Linux and macOS have not been tested on real hardware yet.

### Web

With the [Emscripten SDK](https://emscripten.org) installed and `EMSDK` set:

```
python tools/build_web.py --serve
```

Then open <http://localhost:8000/>.

## Examples

| Program | Shows |
|---|---|
| `viewer [file]` | Any glTF or OBJ model |
| `materials` | Metallic and roughness grid |
| `shadows` | Sun, spot and point light shadows |
| `sponza` | A courtyard (generated, not the Crytek model) with many moving lights; `L` toggles them |
| `showcase [neon\|knots\|lanterns]` | Three scenes made to look good: a neon street, polished metals, a lantern field |
| `clear` | The smallest program |

Drag to orbit, right-drag to pan, scroll to zoom, `H` hides the readout, `Esc` quits.
Every example except `clear` accepts `--screenshot out.png`, `--benchmark frames`,
`--size WxH` and `--assets dir`.

## Using the library

Add the folder to your project:

```cmake
add_subdirectory(PyreRenderer)
target_link_libraries(my_app PRIVATE pyre)
```

Your app creates the window and an OpenGL 3.3 core (or WebGL 2) context. Then:

```cpp
#include <pyre/renderer.h>

pyre::Renderer r({.width = 1280, .height = 720});
auto mesh = r.loadMesh("assets/lantern.glb");
auto mat  = r.createMaterial({.baseColor = {1, 1, 1, 1}, .metallic = 0.0f, .roughness = 0.5f});

pyre::Scene scene;
scene.add(mesh);                                   // materials from the file
scene.add(mesh, mat, pyre::Mat4::translate({3, 0, 0})); // or your own
scene.addLight(pyre::DirectionalLight{.direction = {-0.4f, -1, -0.3f}, .intensity = 3.0f, .castShadows = true});
scene.setEnvironment(r.loadHDR("assets/sky.hdr"));

pyre::Camera camera;
camera.position = {4, 3, 6};

// every frame
r.resize(windowWidth, windowHeight);
r.render(scene, camera);                           // into the bound framebuffer
```

### API at a glance

| Call | Purpose |
|---|---|
| `loadMesh`, `createMesh` | Geometry from a file or from your own vertices |
| `loadTexture`, `createTexture` | PNG, JPEG or raw pixels |
| `createMaterial`, `updateMaterial` | glTF style materials |
| `loadHDR`, `createEnvironment` | Image based lighting |
| `render`, `renderToImage` | Draw to the screen or to memory |
| `drawText`, `saveScreenshot` | Debug readout and captures |
| `settings()` | Shadow sizes and distance, exposure, bloom, FXAA |
| `stats()` | CPU and GPU time, draw calls, triangles |
| `destroy` | Free a mesh, material, texture or environment |

Things to know:

- Call everything on the thread where the context is current. The renderer changes OpenGL
  state; restore your own state after calling it.
- Failed loads return an invalid handle and log why. A texture that cannot be read is
  drawn in pink.
- File paths are UTF-8. Files referenced by a model must sit in the model's folder or below.
- Lights use glTF conventions: inverse square falloff, faded to zero at `range`.
- After a lost WebGL context, destroy the `Renderer` and make a new one.

## Limits

- One UV set; no skinning, animation, morph targets or `KHR_texture_transform`.
- Up to 4 directional lights, 2048 point and spot lights, 128 per cluster, and 24 shadow
  map layers (a spot light takes one, a point light six).
- Transparent surfaces are sorted per mesh part and cast no shadows.
- No temporal anti-aliasing, and no Vulkan or Direct3D back end (all GPU calls are behind
  `src/gfx`).

## Licence

MIT. See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
