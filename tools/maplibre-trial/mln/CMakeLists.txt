# MapLibre Native Qt as a subproject, handed zlib from outside, as Supercell Wx does (external/maplibre-native-qt.cmake there). On Windows MapLibre includes
# Qt's bundled zlib (QtZlib/zlib.h); the vcpkg Qt uses the separate zlib instead, so shim/ answers to that name.
cmake_minimum_required(VERSION 3.24)
project(wxqt-mln C CXX)
add_subdirectory(${MLN_SOURCE} maplibre)
find_package(ZLIB REQUIRED)
target_include_directories(mbgl-core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/shim ${ZLIB_INCLUDE_DIRS})
target_link_libraries(mbgl-core INTERFACE ${ZLIB_LIBRARIES})
