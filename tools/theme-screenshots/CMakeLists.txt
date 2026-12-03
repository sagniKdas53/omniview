# Standalone: cmake -S tools/theme-screenshots -B build-shots [-DSHOT_QT=5]
#             [-DOMNI_SRC=<another OmniView checkout>]
cmake_minimum_required(VERSION 3.16)
project(ThemeScreenshots LANGUAGES CXX C)
set(SHOT_QT 6 CACHE STRING "Qt major version")
set(OMNI_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "OmniView source tree to build against")
find_package(Qt${SHOT_QT} REQUIRED COMPONENTS Test)
add_subdirectory(${OMNI_SRC} omniview)
add_executable(theme_shot theme_shot.cpp)
target_link_libraries(theme_shot PRIVATE omniview_core Qt${SHOT_QT}::Test)
