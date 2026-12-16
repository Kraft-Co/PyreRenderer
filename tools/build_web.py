"""Builds the web examples with Emscripten and, with --serve, serves them locally.

    python tools/build_web.py [--serve] [--port 8000]

Set EMSDK to the Emscripten SDK folder (C:/emsdk is tried on Windows).
"""
import argparse
import functools
import http.server
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build-web")


def find_ninja():
    found = shutil.which("ninja")
    if found:
        return found
    base = r"C:\Program Files\Microsoft Visual Studio"
    for version in ("18", "2022"):
        for edition in ("Community", "Professional", "Enterprise", "BuildTools"):
            path = os.path.join(base, version, edition, "Common7", "IDE", "CommonExtensions", "Microsoft", "CMake",
                                "Ninja", "ninja.exe")
            if os.path.exists(path):
                return path
    sys.exit("ninja was not found; install it or add it to PATH")


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--serve", action="store_true")
    args.add_argument("--port", type=int, default=8000)
    opts = args.parse_args()
    emsdk = os.environ.get("EMSDK", "C:/emsdk")
    toolchain = os.path.join(emsdk, "upstream", "emscripten", "cmake", "Modules", "Platform", "Emscripten.cmake")
    if not os.path.exists(toolchain):
        sys.exit("Emscripten not found; set EMSDK")
    subprocess.check_call(["cmake", "-S", ROOT, "-B", BUILD, "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + find_ninja(),
                           "-DCMAKE_TOOLCHAIN_FILE=" + toolchain, "-DCMAKE_BUILD_TYPE=Release",
                           "-DPYRE_BUILD_TESTS=OFF", "-DPYRE_WERROR=ON"])
    subprocess.check_call(["cmake", "--build", BUILD])
    out = os.path.join(BUILD, "examples")
    shutil.copy(os.path.join(ROOT, "examples", "web", "index.html"), out)
    if opts.serve:
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=out)
        print(f"serving http://localhost:{opts.port}/  (Ctrl+C to stop)")
        http.server.ThreadingHTTPServer(("127.0.0.1", opts.port), handler).serve_forever()


if __name__ == "__main__":
    main()
