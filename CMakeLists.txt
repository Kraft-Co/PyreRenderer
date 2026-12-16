cmake_minimum_required(VERSION 3.20)
project(PyreRenderer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PYRE_BUILD_EXAMPLES "Build the example programs" ${PROJECT_IS_TOP_LEVEL})
option(PYRE_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})
option(PYRE_WERROR "Treat warnings as errors" OFF)

if(MSVC)
    set(PYRE_WARNINGS /W4 /permissive- /utf-8 /Zc:__cplusplus)
    if(PYRE_WERROR)
        list(APPEND PYRE_WARNINGS /WX)
    endif()
else()
    set(PYRE_WARNINGS -Wall -Wextra)
    if(PYRE_WERROR)
        list(APPEND PYRE_WARNINGS -Werror)
    endif()
endif()

file(GLOB_RECURSE PYRE_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.h include/*.h)
add_library(pyre STATIC ${PYRE_SOURCES})
target_include_directories(pyre PUBLIC include PRIVATE src)
target_compile_options(pyre PRIVATE ${PYRE_WARNINGS})
target_compile_features(pyre PUBLIC cxx_std_20)

if(EMSCRIPTEN)
    target_link_options(pyre PUBLIC
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=0
        -sGL_ENABLE_GET_PROC_ADDRESS=1 -lGL)
    # Asset loaders report errors through return values; nothing needs C++ exceptions to escape.
    target_compile_options(pyre PUBLIC -fexceptions)
    target_link_options(pyre PUBLIC -fexceptions)
elseif(WIN32)
    target_link_libraries(pyre PUBLIC opengl32)
else()
    target_link_libraries(pyre PUBLIC ${CMAKE_DL_LIBS})
endif()

if(PYRE_BUILD_EXAMPLES OR PYRE_BUILD_TESTS)
    add_subdirectory(examples)
endif()

if(PYRE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
