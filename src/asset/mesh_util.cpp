#include "asset/model.h"

#include <cmath>

namespace pyre::asset {

void computeNormals(Primitive& p) {
    for (Vertex& v : p.vertices) v.normal = {0, 0, 0};
    for (std::size_t i = 0; i + 2 < p.indices.size(); i += 3) {
        Vertex& a = p.vertices[p.indices[i]];
        Vertex& b = p.vertices[p.indices[i + 1]];
        Vertex& c = p.vertices[p.indices[i + 2]];
        const Vec3 n = cross(b.position - a.position, c.position - a.position);
        a.normal += n;
        b.normal += n;
        c.normal += n;
    }
    for (Vertex& v : p.vertices) v.normal = normalize(v.normal, {0, 1, 0});
}

void computeTangents(Primitive& p) {
    std::vector<Vec3> tan(p.vertices.size()), bitan(p.vertices.size());
    for (std::size_t i = 0; i + 2 < p.indices.size(); i += 3) {
        const std::uint32_t ia = p.indices[i], ib = p.indices[i + 1], ic = p.indices[i + 2];
        const Vertex &a = p.vertices[ia], &b = p.vertices[ib], &c = p.vertices[ic];
        const Vec3 e1 = b.position - a.position, e2 = c.position - a.position;
        const Vec2 d1 = b.uv - a.uv, d2 = c.uv - a.uv;
        const float det = d1.x * d2.y - d2.x * d1.y;
        if (std::fabs(det) < 1e-12f) continue;
        const float r = 1.0f / det;
        const Vec3 t = (e1 * d2.y - e2 * d1.y) * r;
        const Vec3 s = (e2 * d1.x - e1 * d2.x) * r;
        for (const std::uint32_t k : {ia, ib, ic}) {
            tan[k] += t;
            bitan[k] += s;
        }
    }
    for (std::size_t i = 0; i < p.vertices.size(); ++i) {
        Vertex& v = p.vertices[i];
        const Vec3 n = v.normal;
        const Vec3 any = std::fabs(n.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 t = normalize(tan[i] - n * dot(n, tan[i]), normalize(any - n * dot(n, any)));
        // UVs grow downwards in glTF, so the +Y axis of a normal map runs against V.
        const float w = dot(cross(n, t), bitan[i]) < 0.0f ? 1.0f : -1.0f;
        v.tangent = {t.x, t.y, t.z, w};
    }
}

} // namespace pyre::asset
