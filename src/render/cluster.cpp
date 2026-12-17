#include "render/cluster.h"

#include <algorithm>
#include <cmath>

namespace pyre {

int clusterSlice(float depth, float zNear, float zFar) {
    if (depth <= zNear) return 0;
    const float t = std::log(depth / zNear) / std::log(zFar / zNear);
    return std::min(static_cast<int>(t * kClusterZ), kClusterZ - 1);
}

void buildClusters(std::span<const ViewLight> lights, float zNear, float zFar, float tanX, float tanY,
                   Clusters& out) {
    out.lists.resize(kClusterCount);
    for (auto& l : out.lists) l.clear();
    const auto sliceDepth = [&](int i) { return zNear * std::pow(zFar / zNear, static_cast<float>(i) / kClusterZ); };

    for (std::size_t n = 0; n < lights.size() && n < 65535; ++n) {
        const ViewLight& light = lights[n];
        const float depth = -light.position.z, r = light.radius;
        if (depth + r < zNear || depth - r > zFar) continue;
        const int z0 = clusterSlice(depth - r, zNear, zFar), z1 = clusterSlice(depth + r, zNear, zFar);
        for (int z = z0; z <= z1; ++z) {
            const float d0 = sliceDepth(z), d1 = sliceDepth(z + 1);
            // Columns the sphere reaches at the near and far face of the slice.
            const auto range = [&](float p, float tanHalf, int cells, int& first, int& last) {
                const float lo = std::min((p - r) / (d0 * tanHalf), (p - r) / (d1 * tanHalf));
                const float hi = std::max((p + r) / (d0 * tanHalf), (p + r) / (d1 * tanHalf));
                const float a = std::clamp((lo * 0.5f + 0.5f) * static_cast<float>(cells), -1.0f, 1e4f);
                const float b = std::clamp((hi * 0.5f + 0.5f) * static_cast<float>(cells), -1.0f, 1e4f);
                first = std::max(static_cast<int>(std::floor(a)), 0);
                last = std::min(static_cast<int>(std::floor(b)), cells - 1);
            };
            int x0, x1, y0, y1;
            range(light.position.x, tanX, kClusterX, x0, x1);
            range(light.position.y, tanY, kClusterY, y0, y1);
            for (int y = y0; y <= y1; ++y) {
                const float ny0 = static_cast<float>(y) / kClusterY * 2 - 1, ny1 = static_cast<float>(y + 1) / kClusterY * 2 - 1;
                for (int x = x0; x <= x1; ++x) {
                    const float nx0 = static_cast<float>(x) / kClusterX * 2 - 1,
                                nx1 = static_cast<float>(x + 1) / kClusterX * 2 - 1;
                    // Sphere against the box around this cell.
                    const Vec3 lo{std::min(nx0 * tanX * d0, nx0 * tanX * d1), std::min(ny0 * tanY * d0, ny0 * tanY * d1), -d1};
                    const Vec3 hi{std::max(nx1 * tanX * d0, nx1 * tanX * d1), std::max(ny1 * tanY * d0, ny1 * tanY * d1), -d0};
                    const Vec3 closest = max(lo, min(hi, light.position));
                    const Vec3 delta = closest - light.position;
                    if (dot(delta, delta) > r * r) continue;
                    auto& list = out.lists[static_cast<std::size_t>((z * kClusterY + y) * kClusterX + x)];
                    if (list.size() < kMaxLightsPerCluster) list.push_back(static_cast<std::uint16_t>(n));
                }
            }
        }
    }

    out.ranges.assign(kClusterCount * 2, 0);
    out.indices.clear();
    for (std::size_t c = 0; c < kClusterCount; ++c) {
        const auto& list = out.lists[c];
        const std::size_t count = std::min(list.size(), kMaxClusterIndices - out.indices.size());
        out.ranges[c * 2] = static_cast<std::uint32_t>(out.indices.size());
        out.ranges[c * 2 + 1] = static_cast<std::uint32_t>(count);
        out.indices.insert(out.indices.end(), list.begin(), list.begin() + static_cast<std::ptrdiff_t>(count));
    }
}

} // namespace pyre
