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

} // namespace shapes
