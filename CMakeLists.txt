cmake_minimum_required(VERSION 4.2) # cmake min version
project(rlsms)  # project name
set(CMAKE_CXX_STANDARD 23)  # C++ version
set(RAYLIB_VERSION 6.0) # RAYLIB version

# Dependencies
include(FetchContent)   # fetches library
FetchContent_Declare(
        raylib  # checks if raylib is in the machine
        # else go to the url, download
        URL https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_VERSION}.tar.gz
        FIND_PACKAGE_ARGS ${RAYLIB_VERSION}
)
# have prefix like RAYLIB to help prevent collision on multiple project
# only download the libraries on raylib
set(RAYLIB_BUILD_EXAMPLES OFF CACHE INTERNAL "") # building example for raylib
FetchContent_MakeAvailable(raylib)

# SRC Project
set(SOURCE_FILES
        main.cpp
        src/Runner.cpp
        src/MyCamera.cpp
        src/Drone.cpp
        src/DroneSwarm.cpp
)
# rlsms link executable, main.cpp
add_executable(rlsms ${SOURCE_FILES})

# copies resources/ folder into cmake-build-debug/resources
add_custom_command(TARGET rlsms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/resources
        $<TARGET_FILE_DIR:rlsms>/resources
)

# locates .hpp files
# PRIVATE means header files only for target build
target_include_directories(rlsms PRIVATE include resources/shaders)

# link libraries
target_link_libraries(${PROJECT_NAME} raylib)
