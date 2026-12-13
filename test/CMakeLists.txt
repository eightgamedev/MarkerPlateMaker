include(${CMAKE_SOURCE_DIR}/cmake/add_gtest_executable.cmake)

add_gtest_executable(hello_UnitTest)
add_gtest_executable(marker_plate_UnitTest)
target_include_directories(marker_plate_UnitTest SYSTEM PRIVATE "${OCCT_INCLUDE_DIR}")
add_gtest_executable(numeric_input_UnitTest)