#pragma once
// Assigns lights to a grid of view frustum cells, so each pixel only visits nearby lights.
#include <cstdint>
#include <span>
#include <vector>

#include <pyre/math.h>

namespace pyre {

constexpr int kClusterX = 16, kClusterY = 9, kClusterZ = 24;
constexpr int kClusterCount = kClusterX * kClusterY * kClusterZ;
constexpr int kMaxLightsPerCluster = 128;
constexpr std::size_t kMaxClusterIndices = 1024 * 128;

struct ViewLight {
    Vec3 position; // view space, looking down -Z
    float radius;
};

struct Clusters {
    std::vector<std::uint32_t> ranges;  // offset and count per cluster
    std::vector<std::uint32_t> indices; // light numbers
    std::vector<std::vector<std::uint16_t>> lists; // scratch
};

/// Depth slice for a distance in front of the camera. Slices grow exponentially.
int clusterSlice(float depth, float zNear, float zFar);
void buildClusters(std::span<const ViewLight> lights, float zNear, float zFar, float tanHalfX, float tanHalfY,
                   Clusters& out);

} // namespace pyre
