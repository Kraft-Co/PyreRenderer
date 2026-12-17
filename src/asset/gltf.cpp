// glTF 2.0 loader (.gltf with external or data-URI buffers, and .glb), written from the
// Khronos specification. Every offset and count in the file is treated as hostile.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <span>

#include "asset/json.h"
#include "asset/model.h"
#include "core/file.h"

namespace pyre::asset {
namespace {

using json::Value;
using Bytes = std::vector<std::uint8_t>;

constexpr long long kMaxElements = 20'000'000;          // per accessor
constexpr std::size_t kMaxTotalVertices = 20'000'000;   // after instancing
constexpr std::size_t kMaxTotalIndices = 60'000'000;
constexpr std::size_t kMaxFileBytes = std::size_t{512} << 20;
constexpr int kMaxNodeDepth = 128;

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t{p[0]} | std::uint32_t{p[1]} << 8 | std::uint32_t{p[2]} << 16 | std::uint32_t{p[3]} << 24;
}

bool decodeBase64(std::string_view in, Bytes& out) {
    std::uint32_t acc = 0;
    int bits = 0;
    out.reserve(in.size() / 4 * 3);
    for (const char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') break;
        else return false;
        acc = (acc << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>(acc >> bits));
        }
    }
    return true;
}

std::string percentDecode(const std::string& s) {
    const auto hex = [](char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

struct Loader {
    Value doc;
    std::filesystem::path directory;
    std::vector<Bytes> buffers;
    Bytes glbChunk;
    Model& out;
    std::string& error;
    std::size_t totalVertices = 0, totalIndices = 0;

    bool fail(const std::string& why) {
        if (error.empty()) error = why;
        return false;
    }

    /// Resolves a URI relative to the model. Paths that leave its folder are refused.
    bool externalPath(const std::string& uri, std::string& path) {
        const std::string decoded = percentDecode(uri);
        const std::filesystem::path p = detail::pathFromUtf8(decoded);
        if (p.empty() || p.is_absolute() || p.has_root_path() || decoded.find(':') != std::string::npos ||
            decoded.find('\0') != std::string::npos)
            return false;
        for (const auto& part : p)
            if (part == "..") return false;
        path = detail::utf8FromPath(directory / p);
        return true;
    }

    static bool dataUri(const std::string& uri, Bytes& bytes) {
        const std::size_t comma = uri.find(',');
        if (comma == std::string::npos || uri.rfind("data:", 0) != 0) return false;
        if (uri.substr(0, comma).find(";base64") == std::string::npos) return false;
        return decodeBase64(std::string_view(uri).substr(comma + 1), bytes);
    }

    bool loadBuffers() {
        const Value& list = doc["buffers"];
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Value& b = list[i];
            const long long length = b["byteLength"].index();
            if (length < 0 || static_cast<std::size_t>(length) > kMaxFileBytes) return fail("bad buffer byteLength");
            Bytes bytes;
            if (!b["uri"].isString()) {
                if (i != 0 || glbChunk.empty()) return fail("buffer without data");
                bytes = std::move(glbChunk);
            } else if (b["uri"].string().rfind("data:", 0) == 0) {
                if (!dataUri(b["uri"].string(), bytes)) return fail("bad data URI in buffer");
            } else {
                std::string path, why;
                if (!externalPath(b["uri"].string(), path)) return fail("unsafe buffer path: " + b["uri"].string());
                if (!detail::readFile(path, bytes, why, kMaxFileBytes)) return fail(why);
            }
            if (bytes.size() < static_cast<std::size_t>(length)) return fail("buffer is shorter than byteLength");
            bytes.resize(static_cast<std::size_t>(length));
            buffers.push_back(std::move(bytes));
        }
        return true;
    }

    /// The bytes of a bufferView, bounds checked.
    bool view(long long index, std::span<const std::uint8_t>& bytes, long long& stride) {
        const Value& v = doc["bufferViews"][static_cast<std::size_t>(std::max(index, 0LL))];
        const long long buffer = v["buffer"].index();
        const long long offset = v["byteOffset"].isNull() ? 0 : v["byteOffset"].index();
        const long long length = v["byteLength"].index();
        if (index < 0 || v.isNull() || buffer < 0 || static_cast<std::size_t>(buffer) >= buffers.size() || offset < 0 ||
            length < 0)
            return fail("bad bufferView");
        const Bytes& data = buffers[static_cast<std::size_t>(buffer)];
        if (static_cast<std::size_t>(offset) > data.size() ||
            static_cast<std::size_t>(length) > data.size() - static_cast<std::size_t>(offset))
            return fail("bufferView is outside its buffer");
        bytes = std::span(data).subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(length));
        stride = v["byteStride"].isNull() ? 0 : v["byteStride"].index();
        if (stride < 0 || stride > 255) return fail("bad byteStride");
        return true;
    }

    static int componentBytes(long long type) {
        switch (type) {
        case 5120: case 5121: return 1;
        case 5122: case 5123: return 2;
        case 5125: case 5126: return 4;
        default: return 0;
        }
    }

    static double component(const std::uint8_t* p, long long type, bool normalized) {
        switch (type) {
        case 5120: {
            const auto v = static_cast<std::int8_t>(p[0]);
            return normalized ? std::max(v / 127.0, -1.0) : v;
        }
        case 5121: return normalized ? p[0] / 255.0 : p[0];
        case 5122: {
            const auto v = static_cast<std::int16_t>(p[0] | p[1] << 8);
            return normalized ? std::max(v / 32767.0, -1.0) : v;
        }
        case 5123: {
            const int v = p[0] | p[1] << 8;
            return normalized ? v / 65535.0 : v;
        }
        case 5125: return le32(p);
        default: {
            const std::uint32_t bits = le32(p);
            float f;
            std::memcpy(&f, &bits, 4);
            return std::isfinite(f) ? f : 0.0;
        }
        }
    }

    bool elements(std::span<const std::uint8_t> bytes, long long offset, long long stride, long long count,
                  long long type, int comps, bool normalized, std::vector<double>& values,
                  const std::vector<std::uint32_t>* targets) {
        const int size = componentBytes(type);
        const long long element = static_cast<long long>(size) * comps;
        if (stride == 0) stride = element;
        if (offset < 0 || stride < element) return fail("bad accessor layout");
        const auto length = static_cast<long long>(bytes.size());
        if (count > 0 && (offset > length - element || (count - 1) > (length - element - offset) / stride))
            return fail("accessor is outside its bufferView");
        for (long long i = 0; i < count; ++i) {
            const std::size_t at = targets ? (*targets)[static_cast<std::size_t>(i)] : static_cast<std::size_t>(i);
            const std::uint8_t* p = bytes.data() + offset + i * stride;
            for (int c = 0; c < comps; ++c)
                values[at * static_cast<std::size_t>(comps) + static_cast<std::size_t>(c)] =
                    component(p + c * size, type, normalized);
        }
        return true;
    }

    /// Reads an accessor into doubles, `comps` per element.
    bool accessor(long long index, std::vector<double>& values, int& comps, std::size_t& count) {
        const Value& a = doc["accessors"][static_cast<std::size_t>(std::max(index, 0LL))];
        if (index < 0 || a.isNull()) return fail("missing accessor");
        const std::string& type = a["type"].string();
        comps = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
        const long long componentType = a["componentType"].index();
        const long long n = a["count"].index();
        if (!comps || !componentBytes(componentType) || n < 0 || n > kMaxElements) return fail("bad accessor");
        const bool normalized = a["normalized"].boolean();
        count = static_cast<std::size_t>(n);
        if (!a["bufferView"].isNull()) { // refuse a huge count before allocating for it
            std::span<const std::uint8_t> bytes;
            long long stride = 0;
            if (!view(a["bufferView"].index(), bytes, stride)) return false;
            if (count > bytes.size()) return fail("accessor is outside its bufferView");
        }
        values.assign(count * static_cast<std::size_t>(comps), 0.0);
        if (!a["bufferView"].isNull()) {
            std::span<const std::uint8_t> bytes;
            long long stride = 0;
            if (!view(a["bufferView"].index(), bytes, stride)) return false;
            const long long offset = a["byteOffset"].isNull() ? 0 : a["byteOffset"].index();
            if (!elements(bytes, offset, stride, n, componentType, comps, normalized, values, nullptr)) return false;
        } else if (a["sparse"].isNull() && n > 1'000'000) {
            return fail("accessor without data is too large");
        }
        const Value& sparse = a["sparse"];
        if (sparse.isNull()) return true;
        const long long sn = sparse["count"].index();
        if (sn < 0 || sn > n) return fail("bad sparse count");
        std::span<const std::uint8_t> bytes;
        long long stride = 0;
        const Value& idx = sparse["indices"];
        if (!view(idx["bufferView"].index(), bytes, stride)) return false;
        std::vector<double> raw(static_cast<std::size_t>(sn));
        const long long indexType = idx["componentType"].index();
        if (indexType != 5121 && indexType != 5123 && indexType != 5125) return fail("bad sparse index type");
        if (!elements(bytes, idx["byteOffset"].isNull() ? 0 : idx["byteOffset"].index(), 0, sn, indexType, 1, false,
                      raw, nullptr))
            return false;
        std::vector<std::uint32_t> targets(raw.size());
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] >= static_cast<double>(n)) return fail("sparse index out of range");
            targets[i] = static_cast<std::uint32_t>(raw[i]);
        }
        const Value& val = sparse["values"];
        if (!view(val["bufferView"].index(), bytes, stride)) return false;
        return elements(bytes, val["byteOffset"].isNull() ? 0 : val["byteOffset"].index(), 0, sn, componentType, comps,
                        normalized, values, &targets);
    }

    bool loadImages() {
        const Value& images = doc["images"];
        for (std::size_t i = 0; i < images.size(); ++i) {
            const Value& img = images[i];
            ImageSource source;
            source.name = "image " + std::to_string(i);
            if (img["uri"].isString()) {
                const std::string& uri = img["uri"].string();
                if (uri.rfind("data:", 0) == 0) {
                    if (!dataUri(uri, source.bytes)) out.warnings.push_back(source.name + ": bad data URI");
                } else {
                    source.name = uri;
                    if (!externalPath(uri, source.path)) out.warnings.push_back("unsafe image path: " + uri);
                }
            } else if (!img["bufferView"].isNull()) {
                std::span<const std::uint8_t> bytes;
                long long stride = 0;
                if (!view(img["bufferView"].index(), bytes, stride)) return false;
                source.bytes.assign(bytes.begin(), bytes.end());
            }
            out.images.push_back(std::move(source));
        }
        return true;
    }

    TextureRef texture(const Value& info) {
        TextureRef ref;
        if (info.isNull()) return ref;
        const long long t = info["index"].index();
        if (t < 0) return ref;
        const Value& tex = doc["textures"][static_cast<std::size_t>(t)];
        const long long source = tex["source"].index();
        if (source < 0 || static_cast<std::size_t>(source) >= out.images.size()) {
            out.warnings.push_back("texture without a usable image");
            return ref;
        }
        ref.image = static_cast<int>(source);
        if (info["texCoord"].index(0) != 0) out.warnings.push_back("only TEXCOORD_0 is supported");
        const long long s = tex["sampler"].index();
        if (s >= 0) {
            const Value& sampler = doc["samplers"][static_cast<std::size_t>(s)];
            const long long ws = sampler["wrapS"].index(10497), wt = sampler["wrapT"].index(10497);
            ref.repeatS = ws == 10497;
            ref.repeatT = wt == 10497;
            ref.mirrorS = ws == 33648;
            ref.mirrorT = wt == 33648;
            ref.nearest = sampler["magFilter"].index(9729) == 9728;
        }
        return ref;
    }

    void loadMaterials() {
        const Value& list = doc["materials"];
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Value& m = list[i];
            Material mat;
            const Value& pbr = m["pbrMetallicRoughness"];
            const Value& base = pbr["baseColorFactor"];
            MaterialDesc& d = mat.desc;
            d.baseColor = {base[0].real(1), base[1].real(1), base[2].real(1), base[3].real(1)};
            d.metallic = pbr["metallicFactor"].real(1);
            d.roughness = pbr["roughnessFactor"].real(1);
            const Value& e = m["emissiveFactor"];
            const float strength = m["extensions"]["KHR_materials_emissive_strength"]["emissiveStrength"].real(1);
            d.emissive = Vec3{e[0].real(0), e[1].real(0), e[2].real(0)} * strength;
            d.normalScale = m["normalTexture"]["scale"].real(1);
            d.occlusionStrength = m["occlusionTexture"]["strength"].real(1);
            const std::string& mode = m["alphaMode"].string();
            d.alphaMode = mode == "MASK" ? AlphaMode::Mask : mode == "BLEND" ? AlphaMode::Blend : AlphaMode::Opaque;
            d.alphaCutoff = m["alphaCutoff"].real(0.5f);
            d.doubleSided = m["doubleSided"].boolean();
            mat.baseColor = texture(pbr["baseColorTexture"]);
            mat.metallicRoughness = texture(pbr["metallicRoughnessTexture"]);
            mat.normal = texture(m["normalTexture"]);
            mat.occlusion = texture(m["occlusionTexture"]);
            mat.emissive = texture(m["emissiveTexture"]);
            out.materials.push_back(std::move(mat));
        }
    }

    bool primitive(const Value& prim, const Mat4& world, const Mat4& normalMatrix, bool mirrored) {
        const long long mode = prim["mode"].index(4);
        if (mode < 4 || mode > 6) {
            out.warnings.push_back("point and line primitives are skipped");
            return true;
        }
        const Value& attributes = prim["attributes"];
        std::vector<double> data;
        int comps = 0;
        std::size_t count = 0;
        if (!accessor(attributes["POSITION"].index(), data, comps, count)) return false;
        if (comps != 3) return fail("POSITION must be VEC3");
        totalVertices += count;
        if (totalVertices > kMaxTotalVertices) return fail("too many vertices");
        Primitive p;
        p.vertices.resize(count);
        const auto f = [&data](std::size_t i) { return static_cast<float>(data[i]); };
        for (std::size_t i = 0; i < count; ++i)
            p.vertices[i].position = transformPoint(world, {f(i * 3), f(i * 3 + 1), f(i * 3 + 2)});

        bool hasNormals = false, hasTangents = false;
        const auto optional = [&](const char* name, int minComps, int maxComps, bool& present) {
            present = false;
            if (attributes[name].isNull()) return true;
            std::size_t n = 0;
            if (!accessor(attributes[name].index(), data, comps, n)) return false;
            if (n != count || comps < minComps || comps > maxComps) return fail(std::string("bad attribute ") + name);
            present = true;
            return true;
        };
        if (!optional("NORMAL", 3, 3, hasNormals)) return false;
        if (hasNormals)
            for (std::size_t i = 0; i < count; ++i)
                p.vertices[i].normal =
                    normalize(transformVector(normalMatrix, {f(i * 3), f(i * 3 + 1), f(i * 3 + 2)}), {0, 1, 0});
        if (!optional("TANGENT", 4, 4, hasTangents)) return false;
        if (hasTangents)
            for (std::size_t i = 0; i < count; ++i) {
                const Vec3 t = normalize(transformVector(world, {f(i * 4), f(i * 4 + 1), f(i * 4 + 2)}), {1, 0, 0});
                p.vertices[i].tangent = {t.x, t.y, t.z, (f(i * 4 + 3) < 0 ? -1.0f : 1.0f) * (mirrored ? -1.0f : 1.0f)};
            }
        bool present = false;
        if (!optional("TEXCOORD_0", 2, 2, present)) return false;
        if (present)
            for (std::size_t i = 0; i < count; ++i) p.vertices[i].uv = {f(i * 2), f(i * 2 + 1)};
        if (!optional("COLOR_0", 3, 4, present)) return false;
        if (present) {
            const auto n = static_cast<std::size_t>(comps);
            for (std::size_t i = 0; i < count; ++i)
                p.vertices[i].color = {f(i * n), f(i * n + 1), f(i * n + 2), n == 4 ? f(i * n + 3) : 1.0f};
        }

        std::vector<std::uint32_t> indices;
        if (prim["indices"].isNull()) {
            indices.resize(count);
            for (std::size_t i = 0; i < count; ++i) indices[i] = static_cast<std::uint32_t>(i);
        } else {
            std::size_t n = 0;
            if (!accessor(prim["indices"].index(), data, comps, n)) return false;
            if (comps != 1) return fail("indices must be SCALAR");
            indices.resize(n);
            for (std::size_t i = 0; i < n; ++i) {
                if (!(data[i] >= 0 && data[i] < static_cast<double>(count))) return fail("vertex index out of range");
                indices[i] = static_cast<std::uint32_t>(data[i]);
            }
        }
        const std::size_t n = indices.size();
        if (mode == 4) {
            indices.resize(n - n % 3);
            p.indices = std::move(indices);
        } else {
            for (std::size_t i = 2; i < n; ++i) {
                if (mode == 5) // strip: keep the winding of every other triangle
                    p.indices.insert(p.indices.end(), {indices[i - 2], indices[i - 1 + (i & 1)], indices[i - (i & 1)]});
                else
                    p.indices.insert(p.indices.end(), {indices[0], indices[i - 1], indices[i]});
            }
        }
        totalIndices += p.indices.size();
        if (totalIndices > kMaxTotalIndices) return fail("too many indices");
        if (p.indices.empty()) return true;
        if (mirrored)
            for (std::size_t i = 0; i + 2 < p.indices.size(); i += 3) std::swap(p.indices[i + 1], p.indices[i + 2]);
        if (!hasNormals) computeNormals(p);
        if (!hasTangents) computeTangents(p);
        const long long material = prim["material"].index();
        p.material = material >= 0 && static_cast<std::size_t>(material) < out.materials.size()
                         ? static_cast<int>(material)
                         : -1;
        out.primitives.push_back(std::move(p));
        return true;
    }

    bool mesh(long long index, const Mat4& world) {
        const Value& m = doc["meshes"][static_cast<std::size_t>(index)];
        if (m.isNull()) return fail("missing mesh");
        const Vec3 x = world[0].xyz(), y = world[1].xyz(), z = world[2].xyz();
        const bool mirrored = dot(cross(x, y), z) < 0.0f;
        const Mat4 normalMatrix = transpose(inverse(world));
        for (const Value& prim : m["primitives"].items())
            if (!primitive(prim, world, normalMatrix, mirrored)) return false;
        return true;
    }

    bool node(long long index, const Mat4& parent, int depth, std::size_t& visited) {
        const Value& nodes = doc["nodes"];
        if (index < 0 || static_cast<std::size_t>(index) >= nodes.size()) return fail("missing node");
        // The node graph must be a tree; a cycle or heavy sharing would recurse forever.
        if (depth > kMaxNodeDepth || ++visited > nodes.size()) return fail("node hierarchy is not a tree");
        const Value& n = nodes[static_cast<std::size_t>(index)];
        Mat4 local;
        if (n["matrix"].size() == 16) {
            for (int i = 0; i < 16; ++i) local[i / 4][i % 4] = n["matrix"][static_cast<std::size_t>(i)].real();
        } else {
            const Value &t = n["translation"], &r = n["rotation"], &s = n["scale"];
            local = Mat4::compose({t[0].real(), t[1].real(), t[2].real()},
                                  {r[0].real(), r[1].real(), r[2].real(), r[3].real(1)},
                                  {s[0].real(1), s[1].real(1), s[2].real(1)});
        }
        const Mat4 world = parent * local;
        if (!n["mesh"].isNull() && !mesh(n["mesh"].index(0), world)) return false;
        for (const Value& child : n["children"].items())
            if (!node(child.index(), world, depth + 1, visited)) return false;
        return true;
    }

    bool run() {
        const std::string& version = doc["asset"]["version"].string();
        if (version.rfind("2.", 0) != 0) return fail("not a glTF 2.0 file");
        for (const Value& e : doc["extensionsRequired"].items())
            if (e.string() != "KHR_materials_emissive_strength")
                return fail("required extension is not supported: " + e.string());
        if (!loadBuffers() || !loadImages()) return false;
        loadMaterials();
        std::size_t visited = 0;
        const Value& scenes = doc["scenes"];
        if (scenes.size()) {
            const Value& scene = scenes[static_cast<std::size_t>(std::max(doc["scene"].index(0), 0LL))];
            for (const Value& root : scene["nodes"].items())
                if (!node(root.index(), Mat4::identity(), 0, visited)) return false;
        } else {
            for (std::size_t i = 0; i < doc["meshes"].size(); ++i)
                if (!mesh(static_cast<long long>(i), Mat4::identity())) return false;
        }
        if (out.primitives.empty()) return fail("the file contains no triangles");
        return true;
    }
};

} // namespace

bool loadGLTF(const std::string& path, Model& out, std::string& error) {
    Bytes file;
    if (!detail::readFile(path, file, error, kMaxFileBytes)) return false;
    Loader loader{{}, detail::pathFromUtf8(path).parent_path(), {}, {}, out, error};

    std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (file.size() >= 4 && std::memcmp(file.data(), "glTF", 4) == 0) {
        if (file.size() < 20 || le32(&file[4]) != 2 || le32(&file[8]) > file.size() || le32(&file[8]) < 20)
            return loader.fail("bad GLB header");
        const std::size_t total = le32(&file[8]);
        std::size_t at = 12;
        bool haveJson = false;
        while (total - at >= 8) {
            const std::size_t length = le32(&file[at]);
            const std::uint32_t type = le32(&file[at + 4]);
            at += 8;
            if (length > total - at) return loader.fail("GLB chunk is outside the file");
            if (type == 0x4E4F534Au && !haveJson) {
                text = std::string_view(reinterpret_cast<const char*>(file.data() + at), length);
                haveJson = true;
            } else if (type == 0x004E4942u && loader.glbChunk.empty()) {
                loader.glbChunk.assign(file.begin() + static_cast<std::ptrdiff_t>(at),
                                       file.begin() + static_cast<std::ptrdiff_t>(at + length));
            }
            at += length;
        }
        if (!haveJson) return loader.fail("GLB without a JSON chunk");
    }
    if (!json::parse(text, loader.doc, error)) return false;
    return loader.run();
}

} // namespace pyre::asset
