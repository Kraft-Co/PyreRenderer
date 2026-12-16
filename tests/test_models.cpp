// glTF and OBJ loading, including hostile files. Fixtures are written to a temp folder.
#include <cstring>
#include <filesystem>
#include <random>
#include <string>

#include "asset/model.h"
#include "core/file.h"
#include "test.h"

using namespace pyre;
namespace fs = std::filesystem;

namespace {
std::string tempFile(const std::string& name, const std::string& contents) {
    const fs::path dir = fs::temp_directory_path() / "pyre_tests";
    fs::create_directories(dir);
    const std::string path = detail::utf8FromPath(dir / detail::pathFromUtf8(name));
    detail::writeFile(path, contents.data(), contents.size());
    return path;
}

bool gltf(const std::string& text) {
    asset::Model m;
    std::string e;
    return asset::loadGLTF(tempFile("t.gltf", text), m, e);
}

// A triangle: 3 positions (36 bytes) then 3 uint16 indices, as a base64 buffer.
std::string triangle(const std::string& count = "3", const std::string& offset = "0",
                     const std::string& extra = "") {
    return R"({"asset":{"version":"2.0"},"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],)" +
           extra +
           R"("buffers":[{"byteLength":42,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAIA"}],
"bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
"accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3","count":)" +
           count + R"(,"byteOffset":)" + offset +
           R"(},{"bufferView":1,"componentType":5123,"type":"SCALAR","count":3}]})";
}
} // namespace

TEST(gltf_triangle) {
    asset::Model m;
    std::string e;
    CHECK(asset::loadGLTF(tempFile("tri.gltf", triangle()), m, e));
    CHECK(m.primitives.size() == 1);
    if (m.primitives.empty()) return;
    CHECK(m.primitives[0].indices.size() == 3);
    CHECK_NEAR(m.primitives[0].vertices[1].position.x, 1.0f);
    CHECK_NEAR(m.primitives[0].vertices[0].normal.z, 1.0f); // generated
}

TEST(gltf_hostile) {
    CHECK(!gltf(triangle("4")));                    // reads past the view
    CHECK(!gltf(triangle("3", "4")));               // offset pushes it out
    CHECK(!gltf(triangle("999999999999")));         // huge count
    CHECK(!gltf(triangle("-3")));
    CHECK(!gltf(triangle("2")));                    // index 2 is now out of range
    CHECK(!gltf(R"({"asset":{"version":"1.0"}})"));
    CHECK(!gltf(R"({"asset":{"version":"2.0"}})")); // no triangles
    CHECK(!gltf(triangle("3", "0", R"("scenes":[{"nodes":[0]}],"nodes":[{"children":[0]}],)"))); // cycle
    CHECK(!gltf(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4,"uri":"../secret.bin"}]})"));
    CHECK(!gltf("not json at all"));
}

TEST(glb_truncated_and_random) {
    const std::string whole = [] {
        std::string json = triangle();
        while (json.size() % 4) json += ' ';
        std::string out = "glTF";
        const auto put = [&out](std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out += static_cast<char>(v >> (i * 8));
        };
        put(2);
        put(static_cast<std::uint32_t>(20 + json.size()));
        put(static_cast<std::uint32_t>(json.size()));
        put(0x4E4F534A);
        return out + json;
    }();
    asset::Model m;
    std::string e;
    CHECK(asset::loadGLTF(tempFile("t.glb", whole), m, e));
    for (std::size_t n = 0; n < whole.size(); n += 7) {
        asset::Model mm;
        CHECK(!asset::loadGLTF(tempFile("t.glb", whole.substr(0, n)), mm, e));
    }
    std::mt19937 rng(1);
    for (int i = 0; i < 300; ++i) { // must not crash, whatever the result
        std::string broken = whole;
        for (int k = 0; k < 4; ++k) broken[rng() % broken.size()] = static_cast<char>(rng());
        asset::Model mm;
        asset::loadGLTF(tempFile("t.glb", broken), mm, e);
    }
}

TEST(obj_loading) {
    asset::Model m;
    std::string e;
    // Non-ASCII file name, a quad, negative indices.
    const std::string path = tempFile("kw\xC3\xA1"
                                      "drat-\xE5\x9B\x9B.obj",
                                      "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf -4 -3 -2 -1\n");
    CHECK(asset::loadOBJ(path, m, e));
    CHECK(m.primitives.size() == 1 && m.primitives[0].indices.size() == 6);
    for (const char* bad : {"v 0 0 0\nf 1 2 3\n", "f 0 0 0\n", "v 0 0 0\nf -5 -5 -5\n", "", "v x y z\n",
                            "v 0 0 0\nf 99999999999999999999 1 1\n"}) {
        asset::Model mm;
        std::string err;
        CHECK(!asset::loadOBJ(tempFile("bad.obj", bad), mm, err));
    }
}

TEST(missing_files) {
    asset::Model m;
    std::string e;
    CHECK(!asset::loadGLTF("does/not/exist.gltf", m, e));
    CHECK(!e.empty());
    CHECK(!asset::loadOBJ("", m, e));
}
