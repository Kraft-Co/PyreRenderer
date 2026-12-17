add_library(pyre_platform OBJECT platform/win32.cpp platform/web.cpp platform/unsupported.cpp)
target_include_directories(pyre_platform PUBLIC platform)
target_compile_options(pyre_platform PRIVATE ${PYRE_WARNINGS})
if(WIN32)
    target_link_libraries(pyre_platform PUBLIC shell32 user32 gdi32 opengl32)
endif()

function(pyre_example name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE pyre pyre_platform)
    target_include_directories(${name} PRIVATE common)
    target_compile_options(${name} PRIVATE ${PYRE_WARNINGS})
    if(EMSCRIPTEN)
        set_target_properties(${name} PROPERTIES SUFFIX ".html")
        target_link_options(${name} PRIVATE
            "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
            "--preload-file=${PROJECT_SOURCE_DIR}/assets@/assets"
            -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=128MB -sSTACK_SIZE=1MB -sENVIRONMENT=web)
    endif()
endfunction()

if(PYRE_BUILD_EXAMPLES)
    pyre_example(clear clear.cpp)
    pyre_example(viewer viewer.cpp common/app.cpp)
    pyre_example(materials materials.cpp common/app.cpp)
    pyre_example(shadows shadows.cpp common/app.cpp)
    pyre_example(sponza sponza.cpp common/app.cpp)
    pyre_example(showcase showcase.cpp common/app.cpp)
endif()
