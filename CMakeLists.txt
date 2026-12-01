cmake_minimum_required(VERSION 3.15)
project(synth CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW TRUE
)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SUPPORT_MODULE_RAUDIO OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(raylib)


add_executable(synth synth.cpp ui.cpp miniaudio_impl.cpp)
target_link_libraries(synth PRIVATE raylib)

if (APPLE)
    target_link_libraries(synth PRIVATE "-framework IOKit" "-framework Cocoa" "-framework OpenGL")
endif()
