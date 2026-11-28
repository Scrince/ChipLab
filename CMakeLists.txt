cmake_minimum_required(VERSION 3.24)
project(ChipLab VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Test)

add_library(chiplab-pack pack.cpp)
target_include_directories(chiplab-pack PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chiplab-pack PUBLIC Qt6::Core)

add_executable(ChipLab WIN32 MACOSX_BUNDLE main.cpp mainwindow.cpp mapview.cpp tilecatalog.cpp resources.qrc)
target_link_libraries(ChipLab PRIVATE chiplab-pack Qt6::Widgets)
set_target_properties(ChipLab PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "org.chipschallenge.chiplab")

add_executable(chiplab-diagnose diagnose.cpp)
target_link_libraries(chiplab-diagnose PRIVATE chiplab-pack Qt6::Core)

enable_testing()
add_executable(chiplab-pack-tests tests/pack_tests.cpp tilecatalog.cpp)
target_link_libraries(chiplab-pack-tests PRIVATE chiplab-pack Qt6::Test Qt6::Gui)
add_test(NAME chiplab-pack-tests COMMAND chiplab-pack-tests)
