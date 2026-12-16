#pragma once
// Small vector / matrix / quaternion library. Right handed, column-major matrices
// (m[column][row]), clip space depth -1..1, angles in radians.
#include <algorithm>
#include <cmath>

namespace pyre {

constexpr float kPi = 3.14159265358979323846f;
inline float radians(float degrees) { return degrees * (kPi / 180.0f); }

struct Vec2 {
    float x = 0, y = 0;
};

struct Vec3 {
    float x = 0, y = 0, z = 0;
    float& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
    float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    float& operator[](int i) { return i == 0 ? x : i == 1 ? y : i == 2 ? z : w; }
    float operator[](int i) const { return i == 0 ? x : i == 1 ? y : i == 2 ? z : w; }
    Vec3 xyz() const { return {x, y, z}; }
};

inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec3 operator*(float s, Vec3 a) { return a * s; }
inline Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline Vec3 operator/(Vec3 a, float s) { return a * (1.0f / s); }
inline Vec3& operator+=(Vec3& a, Vec3 b) { return a = a + b; }
inline Vec3& operator-=(Vec3& a, Vec3 b) { return a = a - b; }
inline Vec3& operator*=(Vec3& a, float s) { return a = a * s; }

inline Vec4 operator+(Vec4 a, Vec4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline Vec4 operator*(Vec4 a, float s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }

inline float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float dot(Vec4 a, Vec4 b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
/// Returns `fallback` for vectors too short to have a direction.
inline Vec3 normalize(Vec3 v, Vec3 fallback = {0, 0, 1}) {
    const float l = length(v);
    return l > 1e-20f ? v / l : fallback;
}
inline Vec3 min(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline Vec3 max(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
    static Quat fromAxisAngle(Vec3 axis, float angle) {
        const Vec3 a = normalize(axis) * std::sin(angle * 0.5f);
        return {a.x, a.y, a.z, std::cos(angle * 0.5f)};
    }
};

inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat normalized(Quat q) { // not "normalize": braced lists would be ambiguous
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 1e-20f ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : Quat{};
}
inline Vec3 rotate(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = 2.0f * cross(u, v);
    return v + q.w * t + cross(u, t);
}

struct Mat4 {
    Vec4 col[4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    Vec4& operator[](int i) { return col[i]; }
    const Vec4& operator[](int i) const { return col[i]; }
    const float* data() const { return &col[0].x; }

    static Mat4 identity() { return {}; }
    static Mat4 translate(Vec3 t) {
        Mat4 m;
        m[3] = {t.x, t.y, t.z, 1};
        return m;
    }
    static Mat4 scale(Vec3 s) {
        Mat4 m;
        m[0].x = s.x;
        m[1].y = s.y;
        m[2].z = s.z;
        return m;
    }
    static Mat4 scale(float s) { return scale({s, s, s}); }
    static Mat4 rotate(Quat q) {
        q = normalized(q);
        const float x = q.x, y = q.y, z = q.z, w = q.w;
        Mat4 m;
        m[0] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0};
        m[1] = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0};
        m[2] = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0};
        return m;
    }
    static Mat4 rotate(Vec3 axis, float angle) { return rotate(Quat::fromAxisAngle(axis, angle)); }
    static Mat4 compose(Vec3 t, Quat r, Vec3 s);
    static Mat4 perspective(float fovY, float aspect, float zNear, float zFar) {
        const float f = 1.0f / std::tan(fovY * 0.5f);
        Mat4 m;
        m[0].x = f / aspect;
        m[1].y = f;
        m[2] = {0, 0, (zFar + zNear) / (zNear - zFar), -1};
        m[3] = {0, 0, 2 * zFar * zNear / (zNear - zFar), 0};
        return m;
    }
    static Mat4 ortho(float l, float r, float b, float t, float n, float f) {
        Mat4 m;
        m[0].x = 2 / (r - l);
        m[1].y = 2 / (t - b);
        m[2].z = -2 / (f - n);
        m[3] = {-(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1};
        return m;
    }
    static Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) {
        const Vec3 f = normalize(target - eye, {0, 0, -1});
        Vec3 s = cross(f, up);
        if (length(s) < 1e-6f) s = cross(f, std::fabs(f.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 0, 1});
        s = normalize(s);
        const Vec3 u = cross(s, f);
        Mat4 m;
        m[0] = {s.x, u.x, -f.x, 0};
        m[1] = {s.y, u.y, -f.y, 0};
        m[2] = {s.z, u.z, -f.z, 0};
        m[3] = {-dot(s, eye), -dot(u, eye), dot(f, eye), 1};
        return m;
    }
};

inline Vec4 operator*(const Mat4& m, Vec4 v) { return m[0] * v.x + m[1] * v.y + m[2] * v.z + m[3] * v.w; }
inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int i = 0; i < 4; ++i) r[i] = a * b[i];
    return r;
}
inline Mat4 Mat4::compose(Vec3 t, Quat r, Vec3 s) { return translate(t) * rotate(r) * scale(s); }

inline Vec3 transformPoint(const Mat4& m, Vec3 p) { return (m * Vec4{p.x, p.y, p.z, 1}).xyz(); }
inline Vec3 transformVector(const Mat4& m, Vec3 v) { return (m * Vec4{v.x, v.y, v.z, 0}).xyz(); }

inline Mat4 transpose(const Mat4& m) {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) r[c][row] = m[row][c];
    return r;
}

/// General inverse by Gauss-Jordan elimination. Returns identity for singular matrices.
inline Mat4 inverse(const Mat4& m) {
    float a[4][8] = {};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) a[r][c] = m[c][r];
        a[r][4 + r] = 1;
    }
    for (int c = 0; c < 4; ++c) {
        int pivot = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
        if (!(std::fabs(a[pivot][c]) > 1e-20f)) return {};
        for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[pivot][k]);
        const float inv = 1.0f / a[c][c];
        for (int k = 0; k < 8; ++k) a[c][k] *= inv;
        for (int r = 0; r < 4; ++r) {
            if (r == c) continue;
            const float f = a[r][c];
            for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
        }
    }
    Mat4 out;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[c][r] = a[r][4 + c];
    return out;
}

struct Bounds {
    Vec3 lo{1e30f, 1e30f, 1e30f};
    Vec3 hi{-1e30f, -1e30f, -1e30f};
    bool empty() const { return lo.x > hi.x; }
    void add(Vec3 p) {
        lo = min(lo, p);
        hi = max(hi, p);
    }
    void add(const Bounds& b) {
        if (!b.empty()) {
            add(b.lo);
            add(b.hi);
        }
    }
    Vec3 center() const { return (lo + hi) * 0.5f; }
    float radius() const { return empty() ? 0.0f : length(hi - lo) * 0.5f; }
    Bounds transformed(const Mat4& m) const {
        Bounds r;
        if (empty()) return r;
        for (int i = 0; i < 8; ++i)
            r.add(transformPoint(m, {i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z}));
        return r;
    }
};

/// The six planes of a view-projection matrix, for culling.
struct Frustum {
    Vec4 planes[6];
    explicit Frustum(const Mat4& vp) {
        const Mat4 t = transpose(vp);
        for (int i = 0; i < 3; ++i) {
            planes[i * 2] = t[3] + t[i];
            planes[i * 2 + 1] = t[3] + t[i] * -1.0f;
        }
    }
    bool intersects(const Bounds& b) const {
        for (const Vec4& p : planes) {
            const Vec3 v{p.x >= 0 ? b.hi.x : b.lo.x, p.y >= 0 ? b.hi.y : b.lo.y, p.z >= 0 ? b.hi.z : b.lo.z};
            if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0) return false;
        }
        return true;
    }
};

} // namespace pyre
