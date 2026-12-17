#pragma once
// Procedural meshes for the examples.
#include <cmath>
#include <vector>

#include <pyre/renderer.h>

namespace shapes {

inline pyre::MeshHandle sphere(pyre::Renderer& r, float radius, int segments, int rings) {
    std::vector<pyre::Vertex> v;
    std::vector<std::uint32_t> idx;
    for (int y = 0; y <= rings; ++y)
        for (int x = 0; x <= segments; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(segments);
            const float t = static_cast<float>(y) / static_cast<float>(rings);
            const float phi = u * 2 * pyre::kPi, theta = t * pyre::kPi;
            const pyre::Vec3 n{std::sin(theta) * std::sin(phi), std::cos(theta), std::sin(theta) * std::cos(phi)};
            pyre::Vertex p;
            p.position = n * radius;
            p.normal = n;
            p.tangent = {std::cos(phi), 0, -std::sin(phi), 1};
            p.uv = {u, t};
            v.push_back(p);
        }
    const auto stride = static_cast<std::uint32_t>(segments + 1);
    for (std::uint32_t y = 0; y < static_cast<std::uint32_t>(rings); ++y)
        for (std::uint32_t x = 0; x < static_cast<std::uint32_t>(segments); ++x) {
            const std::uint32_t a = y * stride + x, b = a + stride;
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    return r.createMesh(v, idx);
}

/// A box centred on the origin; `size` is its full extent.
inline pyre::MeshHandle box(pyre::Renderer& r, pyre::Vec3 size) {
    std::vector<pyre::Vertex> v;
    std::vector<std::uint32_t> idx;
    const pyre::Vec3 h = size * 0.5f;
    for (int face = 0; face < 6; ++face) {
        const int axis = face / 2, ua = (axis + 1) % 3, va = (axis + 2) % 3;
        const float sign = face % 2 ? -1.0f : 1.0f;
        const auto base = static_cast<std::uint32_t>(v.size());
        for (int corner = 0; corner < 4; ++corner) {
            const float cu = (corner == 1 || corner == 2) ? 1.0f : -1.0f;
            const float cv = corner >= 2 ? 1.0f : -1.0f;
            pyre::Vertex p;
            p.normal = {0, 0, 0};
            p.normal[axis] = sign;
            p.position[axis] = sign * h[axis];
            p.position[ua] = cu * sign * h[ua];
            p.position[va] = cv * h[va];
            p.uv = {cu * 0.5f + 0.5f, 0.5f - cv * 0.5f};
            v.push_back(p);
        }
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(base + k);
    }
    return r.createMesh(v, idx);
}

/// Like box(), but texture coordinates follow world size: one repeat per `tile` units.
inline pyre::MeshHandle boxTiled(pyre::Renderer& r, pyre::Vec3 size, float tile) {
    std::vector<pyre::Vertex> v;
    std::vector<std::uint32_t> idx;
    const pyre::Vec3 h = size * 0.5f;
    for (int face = 0; face < 6; ++face) {
        const int axis = face / 2, ua = (axis + 1) % 3, va = (axis + 2) % 3;
        const float sign = face % 2 ? -1.0f : 1.0f;
        const auto base = static_cast<std::uint32_t>(v.size());
        for (int corner = 0; corner < 4; ++corner) {
            const float cu = (corner == 1 || corner == 2) ? 1.0f : -1.0f;
            const float cv = corner >= 2 ? 1.0f : -1.0f;
            pyre::Vertex p;
            p.normal = {0, 0, 0};
            p.normal[axis] = sign;
            p.position[axis] = sign * h[axis];
            p.position[ua] = cu * sign * h[ua];
            p.position[va] = cv * h[va];
            p.uv = {(cu * 0.5f + 0.5f) * size[ua] / tile, (0.5f - cv * 0.5f) * size[va] / tile};
            // The tangent runs along U, which is the +ua direction mirrored by `sign`.
            p.tangent = {0, 0, 0, 1};
            p.tangent[ua] = sign;
            v.push_back(p);
        }
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(base + k);
    }
    return r.createMesh(v, idx);
}

} // namespace shapes
