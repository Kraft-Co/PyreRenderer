# Third-party material

**There is no third-party code in this repository.** Every source file was written for this
project. Only the C++ standard library, operating system APIs, OpenGL / WebGL and the
Emscripten system headers are used. CMake, compilers, Emscripten and Python are build and
test tools and are not part of the library.

**Assets.** No third-party assets are included. Everything in `assets/` (models, textures
and the sky) is produced by `tools/gen_assets.py`, and everything in `tests/data/` by
`tools/gen_fixtures.py`. The `*.ref.png` files there are the JPEG fixtures decoded by
Windows GDI+ (`tools/decode_jpeg_refs.ps1`), used as an independent reference.

**Published methods.** The code follows public specifications (Khronos glTF 2.0, PNG,
RFC 1950/1951, ITU T.81, Radiance RGBE) and well known graphics techniques (GGX,
height-correlated Smith visibility, split-sum image based lighting, clustered shading,
planar reflections, hemisphere ambient occlusion, FXAA). The tone curve uses the five published constants of Krzysztof Narkowicz's ACES
filmic fit.
