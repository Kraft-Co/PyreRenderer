#include <random>
#include <vector>

#include "render/cluster.h"
#include "test.h"

using namespace pyre;

// Any light that reaches a point must be listed in the point's cluster.
TEST(clusters_never_miss_a_light) {
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const float zNear = 0.1f, zFar = 100, tanY = 0.5f, tanX = tanY * 16 / 9;
    std::vector<ViewLight> lights;
    for (int i = 0; i < 200; ++i)
        lights.push_back({{u(rng) * 40 - 20, u(rng) * 20 - 10, -u(rng) * 60 + 2}, 0.3f + u(rng) * 4});
    Clusters c;
    buildClusters(lights, zNear, zFar, tanX, tanY, c);
    int checked = 0, missed = 0;
    for (int i = 0; i < 20000; ++i) {
        const float depth = zNear * std::pow(zFar / zNear, u(rng));
        const float nx = u(rng) * 2 - 1, ny = u(rng) * 2 - 1;
        const Vec3 p{nx * tanX * depth, ny * tanY * depth, -depth};
        const int x = std::min(static_cast<int>((nx * 0.5f + 0.5f) * kClusterX), kClusterX - 1);
        const int y = std::min(static_cast<int>((ny * 0.5f + 0.5f) * kClusterY), kClusterY - 1);
        const auto cell = static_cast<std::size_t>((clusterSlice(depth, zNear, zFar) * kClusterY + y) * kClusterX + x);
        const std::uint32_t first = c.ranges[cell * 2], count = c.ranges[cell * 2 + 1];
        if (count == kMaxLightsPerCluster) continue;
        for (std::size_t n = 0; n < lights.size(); ++n) {
            if (length(p - lights[n].position) >= lights[n].radius) continue;
            ++checked;
            bool found = false;
            for (std::uint32_t k = 0; k < count; ++k) found = found || c.indices[first + k] == n;
            missed += found ? 0 : 1;
        }
    }
    CHECK(checked > 100);
    CHECK(missed == 0);
}
