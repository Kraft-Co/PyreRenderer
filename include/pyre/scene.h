#pragma once
#include <cstdint>
#include <vector>

#include <pyre/math.h>
#include <pyre/types.h>

namespace pyre {

/// One vertex of a mesh built by the application.
struct Vertex {
    Vec3 position;
    Vec3 normal{0, 1, 0};
    Vec4 tangent{1, 0, 0, 1}; // w is the bitangent sign, as in glTF
    Vec2 uv;                  // (0,0) is the top left of the texture
    Vec4 color{1, 1, 1, 1};   // linear
};

enum class AlphaMode { Opaque, Mask, Blend };
enum class ColorSpace { SRGB, Linear };

/// glTF 2.0 metallic/roughness material. Colors are linear.
struct MaterialDesc {
    Vec4 baseColor{1, 1, 1, 1};
    float metallic = 0.0f;
    float roughness = 0.5f;
    Vec3 emissive{0, 0, 0};
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    TextureHandle baseColorMap;         // sRGB
    TextureHandle metallicRoughnessMap; // linear: G = roughness, B = metallic
    TextureHandle normalMap;            // linear, tangent space, +Y up
    TextureHandle occlusionMap;         // linear: R
    TextureHandle emissiveMap;          // sRGB
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    /// 0..1: how strongly smooth parts of this surface mirror the scene (needs Scene::planarReflection).
    float planarReflection = 0.0f;
};

/// `direction` points the way the light travels.
struct DirectionalLight {
    Vec3 direction{0, -1, 0};
    Vec3 color{1, 1, 1};
    float intensity = 1.0f; // illuminance
    bool castShadows = false;
};

struct PointLight {
    Vec3 position;
    Vec3 color{1, 1, 1};
    float intensity = 1.0f; // luminous intensity
    float range = 10.0f;    // the light fades to zero at this distance
    bool castShadows = false;
};

struct SpotLight {
    Vec3 position;
    Vec3 direction{0, -1, 0};
    Vec3 color{1, 1, 1};
    float intensity = 1.0f;
    float range = 10.0f;
    float innerAngle = radians(20.0f); // half angles
    float outerAngle = radians(30.0f);
    bool castShadows = false;
};

struct Camera {
    Vec3 position{0, 0, 3};
    Vec3 target{0, 0, 0};
    Vec3 up{0, 1, 0};
    float fovY = radians(45.0f);
    float nearPlane = 0.1f;
    float farPlane = 100.0f;
};

/// What to draw. A scene only holds handles and values; the Renderer owns the data.
class Scene {
public:
    struct Instance {
        MeshHandle mesh;
        MaterialHandle material; // invalid: use the materials from the mesh file
        Mat4 transform;
    };

    void add(MeshHandle mesh, const Mat4& transform = Mat4::identity()) { instances.push_back({mesh, {}, transform}); }
    void add(MeshHandle mesh, MaterialHandle material, const Mat4& transform = Mat4::identity()) {
        instances.push_back({mesh, material, transform});
    }
    void addLight(const DirectionalLight& light) { directionalLights.push_back(light); }
    void addLight(const PointLight& light) { pointLights.push_back(light); }
    void addLight(const SpotLight& light) { spotLights.push_back(light); }
    /// Lights the scene from an HDR environment and draws it as the sky.
    void setEnvironment(EnvironmentHandle e) { environment = e; }
    void clear() { *this = Scene{}; }

    std::vector<Instance> instances;
    std::vector<DirectionalLight> directionalLights; // up to 4; the first shadow caster gets cascades
    std::vector<PointLight> pointLights;
    std::vector<SpotLight> spotLights;
    EnvironmentHandle environment;
    float environmentIntensity = 1.0f;
    bool drawSky = true;
    Vec3 background{0.02f, 0.02f, 0.025f}; // used when there is no environment
    Vec3 ambient{0.03f, 0.03f, 0.03f};     // used when there is no environment
    /// Mirror reflections in horizontal surfaces at `reflectionHeight` (wet roads, polished floors).
    /// Materials opt in with MaterialDesc::planarReflection. Costs about one more scene pass.
    bool planarReflection = false;
    float reflectionHeight = 0.0f;
    /// Distance fog, thicker near the ground. density 0 turns it off.
    Vec3 fogColor{0.5f, 0.5f, 0.55f};
    float fogDensity = 0.0f;
    float fogHeightFalloff = 0.0f; // 0: the same everywhere; larger: hugs the ground
};

} // namespace pyre
