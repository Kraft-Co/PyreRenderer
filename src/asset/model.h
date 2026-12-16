#pragma once
// CPU-side result of loading a model file, before anything is uploaded.
#include <cstdint>
#include <string>
#include <vector>

#include <pyre/scene.h>

namespace pyre::asset {

struct ImageSource {
    std::string name;                // for log messages
    std::string path;                // UTF-8 file to read, or empty
    std::vector<std::uint8_t> bytes; // embedded data when path is empty
};

struct TextureRef {
    int image = -1;
    bool repeatS = true, repeatT = true;
    bool mirrorS = false, mirrorT = false;
    bool nearest = false;
    bool valid() const { return image >= 0; }
};

struct Material {
    MaterialDesc desc; // texture handles are filled in after upload
    TextureRef baseColor, metallicRoughness, normal, occlusion, emissive;
};

struct Primitive {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; // triangles
    int material = -1;
};

struct Model {
    std::vector<ImageSource> images;
    std::vector<Material> materials;
    std::vector<Primitive> primitives; // already in model space
    std::vector<std::string> warnings;
};

/// Area-weighted smooth normals.
void computeNormals(Primitive& p);
/// Tangents from the UV layout. Needs normals.
void computeTangents(Primitive& p);

bool loadGLTF(const std::string& utf8Path, Model& out, std::string& error);
bool loadOBJ(const std::string& utf8Path, Model& out, std::string& error);

} // namespace pyre::asset
