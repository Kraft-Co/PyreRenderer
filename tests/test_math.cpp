#include <pyre/math.h>

#include "test.h"

using namespace pyre;

TEST(vectors) {
    CHECK_NEAR(dot(Vec3{1, 2, 3}, Vec3{4, 5, 6}), 32.0f);
    CHECK_NEAR(cross(Vec3{1, 0, 0}, Vec3{0, 1, 0}).z, 1.0f);
    CHECK_NEAR(length(normalize(Vec3{3, 4, 12})), 1.0f);
    CHECK_NEAR(normalize(Vec3{0, 0, 0}).z, 1.0f);
}

TEST(matrix_inverse) {
    const Mat4 m = Mat4::compose({1, 2, 3}, Quat::fromAxisAngle({1, 1, 0}, 0.7f), {2, 3, 4});
    const Mat4 i = m * inverse(m);
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) CHECK_NEAR(i[c][r], c == r ? 1.0f : 0.0f);
    CHECK_NEAR(inverse(Mat4::scale({0, 1, 1}))[0].x, 1.0f); // singular gives identity
}

TEST(quaternion_matches_matrix) {
    const Quat q = Quat::fromAxisAngle({0.3f, 1, 0.2f}, 1.2f);
    const Vec3 v{1, 2, 3};
    const Vec3 a = rotate(q, v), b = transformPoint(Mat4::rotate(q), v);
    CHECK_NEAR(a.x, b.x);
    CHECK_NEAR(a.y, b.y);
    CHECK_NEAR(a.z, b.z);
    const Vec3 quarter = rotate(Quat::fromAxisAngle({0, 1, 0}, kPi / 2), {1, 0, 0});
    CHECK_NEAR(quarter.z, -1.0f);
}

TEST(projection_and_frustum) {
    const Mat4 p = Mat4::perspective(radians(90), 1, 1, 100);
    const Vec4 nearPoint = p * Vec4{0, 0, -1, 1}, farPoint = p * Vec4{0, 0, -100, 1};
    CHECK_NEAR(nearPoint.z / nearPoint.w, -1.0f);
    CHECK_NEAR(farPoint.z / farPoint.w, 1.0f);
    const Frustum f(p * Mat4::lookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0}));
    CHECK(f.intersects({{-1, -1, -1}, {1, 1, 1}}));
    CHECK(!f.intersects({{-1, -1, 10}, {1, 1, 12}}));
    CHECK(!f.intersects({{50, -1, -1}, {52, 1, 1}}));
}
