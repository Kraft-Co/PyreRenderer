// Turns an equirectangular HDR image into the cube maps used for lighting.
#include <algorithm>
#include <cmath>
#include <string>

#include "core/log.h"
#include "render/ibl_shaders.h"
#include "render/renderer_impl.h"
#include "render/shaders.h"

namespace pyre {
namespace {

constexpr int kSkySize = 512, kIrradianceSize = 32, kPrefilterSize = 128, kPrefilterMips = 6, kLutSize = 256;

gfx::Texture cube(int size, int mips) {
    gfx::TextureDesc d;
    d.type = gfx::TextureType::Cube;
    d.format = gfx::Format::RGBA16F;
    d.width = d.height = size;
    d.mips = mips;
    d.filter = gfx::Filter::Trilinear;
    return gfx::createTexture(d);
}

} // namespace

bool Renderer::Impl::createEnvironmentPrograms() {
    const std::string common = std::string(shaders::kCubeCommon) + shaders::kSampling;
    equirectProgram = buildProgram("equirect", shaders::kFullscreenVS,
                                   (std::string(shaders::kCubeCommon) + shaders::kEquirectFS).c_str());
    irradianceProgram = buildProgram("irradiance", shaders::kFullscreenVS, (common + shaders::kIrradianceFS).c_str());
    prefilterProgram = buildProgram("prefilter", shaders::kFullscreenVS, (common + shaders::kPrefilterFS).c_str());
    lutProgram = buildProgram("brdf lut", shaders::kFullscreenVS,
                              (std::string(shaders::kBrdfLutFS) + shaders::kSampling + shaders::kBrdfLutMain).c_str());
    skyProgram = buildProgram("sky", shaders::kSkyVS, shaders::kSkyFS);
    return equirectProgram.id && irradianceProgram.id && prefilterProgram.id && lutProgram.id && skyProgram.id;
}

void Renderer::Impl::createBrdfLut() {
    gfx::TextureDesc d;
    d.format = gfx::Format::RG16F;
    d.width = d.height = kLutSize;
    brdfLut = gfx::createTexture(d);
    gfx::Framebuffer fbo = gfx::createFramebuffer();
    gfx::attachColor(fbo, brdfLut);
    gfx::viewport(0, 0, kLutSize, kLutSize);
    gfx::setState({});
    gfx::useProgram(lutProgram);
    gfx::drawFullscreen(emptyVao);
    gfx::destroy(fbo);
}

std::uint32_t Renderer::Impl::createEnvironment(int w, int h, const float* rgba) {
    // Half floats top out at 65504; larger values would become infinity.
    std::vector<float> clamped(rgba, rgba + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    for (float& v : clamped) v = std::isfinite(v) ? std::clamp(v, 0.0f, 60000.0f) : 0.0f;

    gfx::TextureDesc d;
    d.format = gfx::Format::RGBA16F;
    d.width = w;
    d.height = h;
    d.wrapS = gfx::Wrap::Repeat;
    gfx::Texture source = gfx::createTexture(d, clamped.data());

    Environment env;
    env.sky = cube(kSkySize, 0);
    env.irradiance = cube(kIrradianceSize, 1);
    env.prefiltered = cube(kPrefilterSize, kPrefilterMips);

    gfx::Framebuffer fbo = gfx::createFramebuffer();
    gfx::setState({});
    const auto faces = [&](const gfx::Program& program, const gfx::Texture& target, int level) {
        const int size = std::max(target.width >> level, 1);
        for (int face = 0; face < 6; ++face) {
            gfx::attachColor(fbo, target, level, face);
            gfx::viewport(0, 0, size, size);
            gfx::setInt(program, "uFace", face);
            gfx::drawFullscreen(emptyVao);
        }
    };

    gfx::useProgram(equirectProgram);
    gfx::setInt(equirectProgram, "uSource", 0);
    gfx::bindTexture(0, source);
    faces(equirectProgram, env.sky, 0);
    gfx::generateMips(env.sky);

    gfx::useProgram(irradianceProgram);
    gfx::setInt(irradianceProgram, "uSource", 0);
    gfx::setFloat(irradianceProgram, "uSourceSize", static_cast<float>(kSkySize));
    gfx::bindTexture(0, env.sky);
    faces(irradianceProgram, env.irradiance, 0);

    gfx::useProgram(prefilterProgram);
    gfx::setInt(prefilterProgram, "uSource", 0);
    gfx::setFloat(prefilterProgram, "uSourceSize", static_cast<float>(kSkySize));
    gfx::bindTexture(0, env.sky);
    for (int level = 0; level < kPrefilterMips; ++level) {
        gfx::setFloat(prefilterProgram, "uRoughness",
                      static_cast<float>(level) / static_cast<float>(kPrefilterMips - 1));
        faces(prefilterProgram, env.prefiltered, level);
    }
    gfx::destroy(fbo);
    gfx::destroy(source);
    return environments.add(env);
}

void Renderer::Impl::destroyEnvironment(std::uint32_t id) {
    if (Environment* e = environments.get(id)) {
        gfx::destroy(e->sky);
        gfx::destroy(e->irradiance);
        gfx::destroy(e->prefiltered);
    }
    environments.remove(id);
}

void Renderer::Impl::drawSky(const Environment& env, const Mat4& view, const Mat4& proj, float intensity) {
    Mat4 rotation = view;
    rotation[3] = {0, 0, 0, 1};
    const Mat4 inverseViewProj = inverse(proj * rotation);
    gfx::State state;
    state.depth = gfx::DepthTest::LessEqual;
    state.depthWrite = false;
    gfx::setState(state);
    gfx::useProgram(skyProgram);
    gfx::setMat4(skyProgram, "uInverseViewProj", inverseViewProj.data());
    gfx::setInt(skyProgram, "uSky", 0);
    gfx::setFloat(skyProgram, "uIntensity", intensity);
    gfx::bindTexture(0, env.sky);
    gfx::drawFullscreen(emptyVao);
}

} // namespace pyre
