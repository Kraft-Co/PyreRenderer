#pragma once
// Shared by the example programs: window, orbit camera, frame-time readout and options.
//   --screenshot <png>    render in a hidden window, save and exit
//   --benchmark <frames>  run without vsync, print average frame times and exit
//   --size <w>x<h>        window size
//   --assets <dir>        where the sample assets are
#include <functional>
#include <string>
#include <vector>

#include <pyre/renderer.h>

#include "platform.h"

namespace app {

struct Context {
    pyre::Renderer& renderer;
    pyre::Scene& scene;
    pyre::Camera& camera;
    std::string assets;            // directory, ends with '/'
    std::vector<std::string> args; // arguments the framework did not use
};

struct Demo {
    std::string title;
    std::function<bool(Context&)> setup;
    std::function<void(Context&, float seconds, const platform::Input&)> update; // optional
};

int run(int argc, char** argv, const Demo& demo);

} // namespace app
