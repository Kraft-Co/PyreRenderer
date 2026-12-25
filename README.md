# Pyre Renderer

A 3D renderer in C++20 that you drop into your own app. It loads glTF and OBJ models,
shades them with PBR, and draws with OpenGL 3.3. The same code runs in a browser on WebGL 2.

Everything is written from scratch: the OpenGL loader, the math, the JSON, glTF, OBJ, PNG,
JPEG, HDR and zlib code. There are no dependencies beyond the C++ standard library, the OS
and OpenGL itself.

![A wet neon street at night](docs/screenshots/city_street.png)

| | |
|---|---|
| ![Looking down the same street from a balcony](docs/screenshots/city_balcony.png) | ![Metal and lacquer knots reflected in a glossy floor](docs/screenshots/knots.png) |
| ![A field of lanterns at dusk](docs/screenshots/lanterns.png) | ![A courtyard with 256 moving lights](docs/screenshots/courtyard.png) |

## What it does

- glTF 2.0 (`.gltf`, `.glb`) and OBJ/MTL
- Metallic/roughness materials with base colour, normal, metal-rough, occlusion and emissive maps
- Directional, point and spot lights. Hundreds of point lights are fine (clustered shading)
- Image based lighting from `.hdr` files, and a sky
- Shadows: cascaded for the sun, plus spot and point light shadows
- Mirror reflections on flat floors (wet roads, polished tiles) and screen-space ambient occlusion
- Distance fog that hugs the ground
- Float render target with auto exposure, bloom, ACES tone mapping and FXAA
- Errors never throw out of the public API. They go to a log callback and the call returns an empty handle.
- Every file parser checks sizes and offsets before it trusts them

## Speed

Laptop RTX 3060, 1920x1080, vsync off, with sun shadows and ambient occlusion. These vary a
fair bit with what else the PC is doing:

| Scene | Frame time |
|---|---|
| Courtyard, no point lights | 2.2 ms |
| Courtyard, 256 point lights | 3 to 3.5 ms |
| Courtyard, 1024 point lights | 5 to 6 ms |
| Neon street (1800 draw calls, mirror pass, 400 lights) | 5 to 8 ms |

Try it: `sponza --benchmark 600 --size 1920x1080 --lights 256`.

Repeated objects are drawn with instancing. In a browser the street scene is still the
heaviest one; the other examples run at the screen's refresh rate.

## Building

You need CMake 3.20+ and a C++20 compiler.

**Windows** (Visual Studio 2022 or newer)

```
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release
build\examples\Release\city.exe
```

**Linux**

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

The library and unit tests build on Linux, and CI checks that. The example windows only
exist for Windows and the web so far, so on Linux the examples just print a message. I
haven't run it on real Linux or macOS hardware.

**Web** (needs the [Emscripten SDK](https://emscripten.org), with `EMSDK` set)

```
python tools/build_web.py --serve
```

Then open <http://localhost:8000/>.

## Examples

| Program | What it shows |
|---|---|
| `city [street\|balcony]` | A detailed night street: neon, wet road reflections, fog, traffic |
| `showcase [knots\|lanterns]` | Polished metals on a mirror floor, and a field of lanterns |
| `sponza` | A courtyard with lots of moving lights. `L` toggles them |
| `shadows` | Sun, spot and point light shadows |
| `materials` | A grid of metal and rough materials |
| `viewer [file]` | Look at any glTF or OBJ file |
| `clear` | The smallest possible program |

Drag to orbit, right-drag to pan, scroll to zoom, `H` hides the frame time, `Esc` quits.
All of them take `--screenshot out.png`, `--benchmark frames`, `--size WxH` and `--assets dir`.

## Using it

```cmake
add_subdirectory(PyreRenderer)
target_link_libraries(my_app PRIVATE pyre)
```

You make the window and the OpenGL 3.3 core (or WebGL 2) context. Then:

```cpp
#include <pyre/renderer.h>

pyre::Renderer r({.width = 1280, .height = 720});
auto mesh = r.loadMesh("assets/lantern.glb");
auto mat  = r.createMaterial({.baseColor = {1, 1, 1, 1}, .metallic = 0.0f, .roughness = 0.5f});

pyre::Scene scene;
scene.add(mesh);                                        // materials from the file
scene.add(mesh, mat, pyre::Mat4::translate({3, 0, 0})); // or your own
scene.addLight(pyre::DirectionalLight{.direction = {-0.4f, -1, -0.3f}, .intensity = 3.0f, .castShadows = true});
scene.setEnvironment(r.loadHDR("assets/sky.hdr"));

pyre::Camera camera;
camera.position = {4, 3, 6};

// each frame
r.resize(windowWidth, windowHeight);
r.render(scene, camera);                                // into the framebuffer that is bound
```

| Call | Does |
|---|---|
| `loadMesh`, `createMesh` | Geometry from a file or your own vertices |
| `loadTexture`, `createTexture` | PNG, JPEG or raw pixels |
| `createMaterial`, `updateMaterial` | glTF-style materials |
| `loadHDR`, `createEnvironment` | Environment lighting |
| `render`, `renderToImage` | Draw to the screen or to memory |
| `drawText`, `saveScreenshot` | Debug text and captures |
| `settings()` | Shadow sizes, exposure, bloom, FXAA, ambient occlusion |
| `stats()` | CPU and GPU time, draw calls, triangles |
| `destroy` | Free a mesh, material, texture or environment |

Things to know:

- Use it on the thread that owns the context. It changes OpenGL state, so restore yours afterwards.
- A texture that can't be loaded shows up pink. A model that can't be loaded gives an invalid handle and a log message.
- File paths are UTF-8. Files a model refers to have to sit next to it or below it.
- For mirror floors set `scene.planarReflection = true`, `scene.reflectionHeight`, and
  `planarReflection` on the floor's material.
- On the web, if the context is lost, destroy the `Renderer` and make a new one.

## Limits

- One UV set. No skinning, animation, morph targets or `KHR_texture_transform`.
- 4 directional lights, 2048 point and spot lights, 128 per cluster, 24 shadow layers (a
  spot light uses one, a point light six).
- Mirror reflections work for one flat horizontal plane.
- Transparent surfaces are sorted per mesh part and cast no shadows.
- No temporal anti-aliasing. All GPU calls live in `src/gfx`, so a Vulkan or D3D12 back end
  could be added, but there isn't one.

## About the example scenes

I'm not much of a 3D modeller, so I used AI to make the test scenes: the city, the courtyard,
the lantern, the knots, the sky and all the textures. They are generated by the scripts in
`tools/` and the code in `examples/`, not made by hand in a modelling program. They are there
to test and show off the renderer, and you can swap in your own models.

## Licence

MIT. See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
