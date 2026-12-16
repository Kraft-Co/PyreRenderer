file(GLOB PYRE_UNIT_SOURCES CONFIGURE_DEPENDS test_*.cpp)
add_executable(pyre_unit_tests main.cpp ${PYRE_UNIT_SOURCES})
# The tests reach into private headers on purpose.
target_include_directories(pyre_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(pyre_unit_tests PRIVATE pyre)
target_compile_options(pyre_unit_tests PRIVATE ${PYRE_WARNINGS})
add_test(NAME unit COMMAND pyre_unit_tests)
target_compile_definitions(pyre_unit_tests PRIVATE PYRE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
