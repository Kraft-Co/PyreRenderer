cmake_minimum_required(VERSION 3.20)
project(Lumorel VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LUMOREL_BUILD_EXAMPLES "Build the example programs" ${PROJECT_IS_TOP_LEVEL})
option(LUMOREL_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})
option(LUMOREL_WERROR "Treat warnings as errors" OFF)

if(MSVC)
    set(LUMOREL_WARNINGS /W4 /permissive- /utf-8 /Zc:__cplusplus)
    if(LUMOREL_WERROR)
        list(APPEND LUMOREL_WARNINGS /WX)
    endif()
else()
    set(LUMOREL_WARNINGS -Wall -Wextra)
    if(LUMOREL_WERROR)
        list(APPEND LUMOREL_WARNINGS -Werror)
    endif()
endif()

file(GLOB_RECURSE LUMOREL_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.h include/*.h)
add_library(lumorel STATIC ${LUMOREL_SOURCES})
target_include_directories(lumorel PUBLIC include PRIVATE src)
target_compile_options(lumorel PRIVATE ${LUMOREL_WARNINGS})
target_compile_features(lumorel PUBLIC cxx_std_20)

if(EMSCRIPTEN)
    target_link_options(lumorel PUBLIC
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=0
        -sGL_ENABLE_GET_PROC_ADDRESS=1 -lGL)
    # Asset loaders report errors through return values; nothing needs C++ exceptions to escape.
    target_compile_options(lumorel PUBLIC -fexceptions)
    target_link_options(lumorel PUBLIC -fexceptions)
elseif(WIN32)
    target_link_libraries(lumorel PUBLIC opengl32)
else()
    target_link_libraries(lumorel PUBLIC ${CMAKE_DL_LIBS})
endif()

if(LUMOREL_BUILD_EXAMPLES OR LUMOREL_BUILD_TESTS)
    add_subdirectory(examples)
endif()

if(LUMOREL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
