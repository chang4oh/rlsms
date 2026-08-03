cmake_minimum_required(VERSION 4.2)

# Name of the whole CMake project.
# This is NOT the executable name.
project(rlsms)

# Set C++ version for every target unless overridden.
set(CMAKE_CXX_STANDARD 23)

# Raylib version we want to download.
set(RAYLIB_VERSION 6.0)


# -----------------------------
# Download raylib dependency
# -----------------------------

# Enables FetchContent functionality.
# FetchContent downloads and builds external libraries.
include(FetchContent)

FetchContent_Declare(
        raylib

        # Download raylib source code from GitHub.
        URL https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_VERSION}.tar.gz

        # If raylib is already installed, try to use it.
        FIND_PACKAGE_ARGS ${RAYLIB_VERSION}
)

# Don't build raylib example programs.
# Only build the library itself.
set(RAYLIB_BUILD_EXAMPLES OFF CACHE INTERNAL "")

# Actually downloads/configures raylib.
FetchContent_MakeAvailable(raylib)

# -----------------------------
# Download rlImGui
# -----------------------------
FetchContent_Declare(
        rlimgui
        GIT_REPOSITORY https://github.com/raylib-extras/rlImGui.git
        GIT_TAG main
)
FetchContent_MakeAvailable(rlimgui)

FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG docking
)
FetchContent_MakeAvailable(imgui)

# Build rlImGui + ImGui as one static library ourselves,
# since rlImGui doesn't ship a CMake target.
add_library(rlImGui STATIC
        ${rlimgui_SOURCE_DIR}/rlImGui.cpp
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/imgui_demo.cpp
)

target_include_directories(rlImGui PUBLIC
        ${rlimgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}
)

target_link_libraries(rlImGui PUBLIC raylib)

# -----------------------------
# Create a reusable setup function
# -----------------------------

# Function name:
# setup_raylib_target
#
# It takes ONE argument:
# target = executable name
#
# Example:
# setup_raylib_target(rlsms)
#
# Inside the function:
# ${target} becomes "rlsms"
#
function(setup_raylib_target target)

    # Link this executable with raylib.
    #
    # Example:
    # target_link_libraries(rlsms PRIVATE raylib)
    #
    target_link_libraries(${target} PRIVATE raylib rlImGui)


    # Tell this executable where to find headers.
    #
    # Example:
    # #include "Drone.hpp"
    #
    # searches:
    # include/
    # resources/shaders/
    #
    target_include_directories(${target} PRIVATE
            include
            resources/shaders
    )


    # After building the executable,
    # copy resources folder beside the .exe
    #
    # Example result:
    #
    # cmake-build-debug/
    #     rlsms.exe
    #     resources/
    #          drone.png
    #
    add_custom_command(
            TARGET ${target}
            POST_BUILD

            COMMAND ${CMAKE_COMMAND} -E copy_directory

            # Source folder
            ${CMAKE_SOURCE_DIR}/resources

            # Destination folder
            $<TARGET_FILE_DIR:${target}>/resources
    )

endfunction()



# -----------------------------
# Main application
# -----------------------------

add_executable(
        rlsms

        main.cpp
        src/Runner.cpp
        src/MyCamera.cpp
        src/Drone.cpp
        src/DroneSwarm.cpp
)


# Apply raylib settings:
# - link raylib
# - include directories
# - copy resources
setup_raylib_target(rlsms)



# -----------------------------
# Test application
# -----------------------------

add_executable(
        rlsms2

        test.cpp
)


# Same setup as the main program.
# No need to rewrite all the commands.
setup_raylib_target(rlsms2)