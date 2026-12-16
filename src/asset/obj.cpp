// Wavefront OBJ and MTL loader.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <map>
#include <string_view>
#include <tuple>

#include "asset/model.h"
#include "core/file.h"

namespace pyre::asset {
namespace {

constexpr std::size_t kMaxFileBytes = std::size_t{512} << 20;
constexpr std::size_t kMaxElements = 20'000'000;

/// Splits a line into whitespace separated words.
struct Words {
    std::string_view s;
    std::string_view next() {
        const std::size_t a = s.find_first_not_of(" \t\r");
        if (a == std::string_view::npos) {
            s = {};
            return {};
        }
        std::size_t b = s.find_first_of(" \t\r", a);
        if (b == std::string_view::npos) b = s.size();
        const std::string_view w = s.substr(a, b - a);
        s.remove_prefix(b);
        return w;
    }
    std::string_view rest() const {
        const std::size_t a = s.find_first_not_of(" \t\r");
        if (a == std::string_view::npos) return {};
        return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
    }
    float number(float fallback = 0) {
        std::string_view w = next();
        if (!w.empty() && w[0] == '+') w.remove_prefix(1);
        float v = fallback;
        const auto r = std::from_chars(w.data(), w.data() + w.size(), v);
        return r.ec == std::errc() && std::isfinite(v) ? v : fallback;
    }
};

template <class F> void eachLine(const std::vector<std::uint8_t>& file, F&& f) {
    std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        const std::size_t comment = line.find('#');
        if (comment != std::string_view::npos) line = line.substr(0, comment);
        Words words{line};
        const std::string_view key = words.next();
        if (!key.empty()) f(key, words);
    }
}

/// A path named inside an OBJ or MTL file, resolved next to it. Empty if it is unsafe.
std::string resolve(const std::filesystem::path& dir, std::string_view name) {
    std::string n(name);
    std::replace(n.begin(), n.end(), '\\', '/');
    const std::filesystem::path p = detail::pathFromUtf8(n);
    if (p.empty() || p.is_absolute() || p.has_root_path() || n.find(':') != std::string::npos) return {};
    for (const auto& part : p)
        if (part == "..") return {};
    return detail::utf8FromPath(dir / p);
}

void loadMTL(const std::string& path, const std::filesystem::path& dir, Model& out,
             std::map<std::string, int, std::less<>>& names) {
    std::vector<std::uint8_t> file;
    std::string error;
    if (!detail::readFile(path, file, error, kMaxFileBytes)) {
        out.warnings.push_back(error);
        return;
    }
    Material* m = nullptr;
    std::map<std::string, int> images;
    const auto map = [&](Words& w, TextureRef& ref) {
        // Skip options such as "-bm 1.0"; the file name is what remains.
        std::string_view rest = w.rest();
        while (!rest.empty() && rest[0] == '-') {
            Words o{rest};
            const std::string_view flag = o.next();
            const int arguments = flag == "-o" || flag == "-s" || flag == "-t" ? 3 : flag == "-mm" ? 2 : 1;
            for (int i = 0; i < arguments; ++i) o.next();
            rest = o.rest();
        }
        if (rest.empty()) return;
        const std::string file_ = resolve(dir, rest);
        if (file_.empty()) {
            out.warnings.push_back("unsafe texture path: " + std::string(rest));
            return;
        }
        const auto it = images.find(file_);
        if (it != images.end()) {
            ref.image = it->second;
            return;
        }
        ref.image = static_cast<int>(out.images.size());
        images[file_] = ref.image;
        out.images.push_back({std::string(rest), file_, {}});
    };
    bool explicitRoughness = false;
    eachLine(file, [&](std::string_view key, Words& w) {
        if (key == "newmtl") {
            names[std::string(w.rest())] = static_cast<int>(out.materials.size());
            out.materials.emplace_back();
            m = &out.materials.back();
            m->desc.roughness = 0.8f;
            explicitRoughness = false;
            return;
        }
        if (!m) return;
        MaterialDesc& d = m->desc;
        const auto color = [&w] {
            const float r = w.number();
            const float g = w.number(r);
            return Vec3{r, g, w.number(r)};
        };
        if (key == "Kd") {
            const Vec3 c = color();
            d.baseColor = {c.x, c.y, c.z, d.baseColor.w};
        } else if (key == "Ke") {
            d.emissive = color();
        } else if (key == "d" || key == "Tr") {
            const float v = w.number(1);
            d.baseColor.w = std::clamp(key == "d" ? v : 1.0f - v, 0.0f, 1.0f);
            if (d.baseColor.w < 1.0f) d.alphaMode = AlphaMode::Blend;
        } else if (key == "Ns" && !explicitRoughness) {
            // Blinn-Phong exponent to roughness.
            d.roughness = std::clamp(std::sqrt(std::sqrt(2.0f / (std::max(w.number(), 0.0f) + 2.0f))), 0.05f, 1.0f);
        } else if (key == "Pr") {
            d.roughness = w.number(0.8f);
            explicitRoughness = true;
        } else if (key == "Pm") {
            d.metallic = w.number();
        } else if (key == "map_Kd") {
            map(w, m->baseColor);
            if (d.baseColor.x == 0 && d.baseColor.y == 0 && d.baseColor.z == 0) d.baseColor = {1, 1, 1, d.baseColor.w};
        } else if (key == "map_Ke") {
            map(w, m->emissive);
            if (d.emissive.x == 0 && d.emissive.y == 0 && d.emissive.z == 0) d.emissive = {1, 1, 1};
        } else if (key == "norm" || key == "map_Bump" || key == "map_bump" || key == "bump") {
            map(w, m->normal);
        }
    });
}

} // namespace

bool loadOBJ(const std::string& path, Model& out, std::string& error) {
    std::vector<std::uint8_t> file;
    if (!detail::readFile(path, file, error, kMaxFileBytes)) return false;
    const std::filesystem::path dir = detail::pathFromUtf8(path).parent_path();

    std::vector<Vec3> positions, normals;
    std::vector<Vec2> uvs;
    std::map<std::string, int, std::less<>> materialNames;

    struct Group {
        Primitive primitive;
        std::map<std::tuple<long long, long long, long long>, std::uint32_t> lookup;
        std::vector<long long> positionIndex;
        bool missingNormals = false;
    };
    std::map<int, Group> groups; // by material
    int material = -1;
    std::size_t corners = 0;

    eachLine(file, [&](std::string_view key, Words& w) {
        if (!error.empty()) return;
        if (positions.size() > kMaxElements || normals.size() > kMaxElements || uvs.size() > kMaxElements ||
            corners > kMaxElements * 3) {
            error = "OBJ file is too large";
            return;
        }
        if (key == "v") {
            const float x = w.number(), y = w.number(), z = w.number();
            positions.push_back({x, y, z});
        } else if (key == "vn") {
            const float x = w.number(), y = w.number(), z = w.number();
            normals.push_back({x, y, z});
        } else if (key == "vt") {
            const float u = w.number(), v = w.number();
            uvs.push_back({u, 1.0f - v}); // OBJ has V going up
        } else if (key == "mtllib") {
            const std::string lib = resolve(dir, w.rest());
            if (lib.empty()) out.warnings.push_back("unsafe mtllib path");
            else loadMTL(lib, dir, out, materialNames);
        } else if (key == "usemtl") {
            const auto it = materialNames.find(w.rest());
            material = it == materialNames.end() ? -1 : it->second;
        } else if (key == "f") {
            Group& g = groups[material];
            std::vector<std::uint32_t> face;
            for (std::string_view word = w.next(); !word.empty(); word = w.next()) {
                long long index[3] = {0, 0, 0}; // position, uv, normal
                const char* p = word.data();
                const char* const end = p + word.size();
                for (int k = 0; k < 3 && p < end; ++k) {
                    const auto r = std::from_chars(p, end, index[k]);
                    p = r.ptr;
                    if (p < end && *p == '/') ++p;
                    else break;
                }
                const long long sizes[3] = {static_cast<long long>(positions.size()),
                                            static_cast<long long>(uvs.size()),
                                            static_cast<long long>(normals.size())};
                for (int k = 0; k < 3; ++k) {
                    if (index[k] < 0) index[k] = index[k] >= -sizes[k] ? index[k] + sizes[k] + 1 : -1;
                    if (index[k] < 0 || index[k] > sizes[k] || (k == 0 && index[k] == 0)) {
                        error = "OBJ face index out of range";
                        return;
                    }
                }
                ++corners;
                const auto id = std::make_tuple(index[0], index[1], index[2]);
                auto found = g.lookup.find(id);
                if (found == g.lookup.end()) {
                    Vertex v;
                    v.position = positions[static_cast<std::size_t>(index[0] - 1)];
                    if (index[1]) v.uv = uvs[static_cast<std::size_t>(index[1] - 1)];
                    if (index[2]) v.normal = normalize(normals[static_cast<std::size_t>(index[2] - 1)], {0, 1, 0});
                    else g.missingNormals = true;
                    found = g.lookup.emplace(id, static_cast<std::uint32_t>(g.primitive.vertices.size())).first;
                    g.primitive.vertices.push_back(v);
                    g.positionIndex.push_back(index[0]);
                }
                face.push_back(found->second);
            }
            for (std::size_t i = 2; i < face.size(); ++i)
                g.primitive.indices.insert(g.primitive.indices.end(), {face[0], face[i - 1], face[i]});
        }
    });
    if (!error.empty()) return false;

    for (auto& [mat, g] : groups) {
        Primitive& p = g.primitive;
        if (p.indices.empty()) continue;
        if (g.missingNormals) {
            // Smooth over positions, so UV seams do not show up as creases.
            std::map<long long, Vec3> sum;
            for (std::size_t i = 0; i + 2 < p.indices.size(); i += 3) {
                const Vec3 a = p.vertices[p.indices[i]].position;
                const Vec3 n = cross(p.vertices[p.indices[i + 1]].position - a, p.vertices[p.indices[i + 2]].position - a);
                for (int k = 0; k < 3; ++k) sum[g.positionIndex[p.indices[i + static_cast<std::size_t>(k)]]] += n;
            }
            for (std::size_t i = 0; i < p.vertices.size(); ++i)
                p.vertices[i].normal = normalize(sum[g.positionIndex[i]], {0, 1, 0});
        }
        computeTangents(p);
        p.material = mat;
        out.primitives.push_back(std::move(p));
    }
    if (out.primitives.empty()) {
        error = "the file contains no faces";
        return false;
    }
    return true;
}

} // namespace pyre::asset
