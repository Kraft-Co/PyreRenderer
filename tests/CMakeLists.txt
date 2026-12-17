file(GLOB PYRE_UNIT_SOURCES CONFIGURE_DEPENDS test_*.cpp)
add_executable(pyre_unit_tests main.cpp ${PYRE_UNIT_SOURCES})
# The tests reach into private headers on purpose.
target_include_directories(pyre_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(pyre_unit_tests PRIVATE pyre)
target_compile_options(pyre_unit_tests PRIVATE ${PYRE_WARNINGS})
target_compile_definitions(pyre_unit_tests PRIVATE PYRE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME unit COMMAND pyre_unit_tests)

add_executable(pyre_render_tests render_tests.cpp)
target_include_directories(pyre_render_tests PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/examples/common)
target_link_libraries(pyre_render_tests PRIVATE pyre pyre_platform)
target_compile_options(pyre_render_tests PRIVATE ${PYRE_WARNINGS})
target_compile_definitions(pyre_render_tests PRIVATE
    PYRE_TEST_REFS="${CMAKE_CURRENT_SOURCE_DIR}/refs" PYRE_ASSETS="${PROJECT_SOURCE_DIR}/assets")
add_test(NAME render COMMAND pyre_render_tests)
set_tests_properties(render PROPERTIES SKIP_RETURN_CODE 77)
