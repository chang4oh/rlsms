# rlsms — Interactive Drone Light Show Simulator

A C++23 and raylib-based simulation platform for interactive aerial messaging. The project explores how a drone swarm can form and continuously scroll audience messages using a shared, reusable fleet of simulated drones.

## Features

- Interactive three-dimensional (3D) drone light show visualization
- Simulated staggered takeoff, flight, return, and landing
- Variable-width, seven-row drone font loaded from a comma-separated values (CSV) file
- Continuous right-to-left scrolling with reusable drone queues
- Multiple message authors, user colors, history filtering, and live typing previews
- Configurable display dimensions, drone count, rotation, spacing, and scrolling speed
- Proximity checking and placement warnings
- Instanced rendering, lighting shaders, bloom, and a procedural starfield
- Automated tests for messaging, capacity calculations, queues, and drone motion

## Technology Stack

| Technology | Version |
| --- | --- |
| C++ | C++23 |
| CMake | 4.2 or later |
| raylib | 6.0 |
| Dear ImGui | Docking branch |
| rlImGui | Main branch |

## Build and Run

Install a C++23-compatible compiler, CMake 4.2 or later, Ninja, and Git. On Linux, install the system development libraries required by raylib for graphics and windowing.

The CMake configuration uses FetchContent to obtain raylib, Dear ImGui, and rlImGui. Internet access is needed when dependencies are not already available.

```bash
git clone https://github.com/chang4oh/rlsms.git
cd rlsms
cmake -S . -B build -G Ninja
cmake --build build
```

Run from the repository root so the font and resources are available:

```bash
# Linux
./build/rlsms

# Windows (Git Bash)
./build/rlsms.exe
```

CMake copies the `resources/` directory beside the executable. If launching from inside `build/`, also copy `drone_font_clean.csv` into that directory.

## Usage

1. Press **F1** to enter write mode.
2. Select or create a message author, type a message, and press Enter or Send.
3. Press **F5** to initiate the simulated swarm takeoff.
4. Adjust the physical display and ticker settings in the Drone display panel.
5. Press **F5** again to initiate the return and landing sequence.

### Controls

| Key | Action |
| --- | --- |
| F1 | Toggle write mode / camera mode |
| F2 | Reset ground layout |
| F3 | Reset display grid |
| F4 | Randomize drone color |
| F5 | Toggle takeoff / landing |
| F6 | Show or hide the physical display grid |
| F7 / Tab | Toggle instructions |
| F11 | Toggle fullscreen |
| Arrow keys | Move the display horizontally or vertically |
| Y / H | Move the display along the depth axis |
| R / F | Adjust display pitch |
| T / G | Adjust display yaw |
| + / − | Increase / decrease drone count |
| P / O | Increase / decrease display line count |

Write mode enables the mouse cursor and pauses camera input. Camera mode returns control to the 3D scene.

## How the Display Works

```mermaid
flowchart TD
    A[User message] --> B[Shared message history]
    B --> C[Cached ticker reel]
    D[CSV drone font] --> E[Physical glyph columns]
    C --> E
    E --> F[Reserve drones by display line and row]
    F --> G[Enter at right edge]
    G --> H[Scroll across display]
    H --> I[Exit left edge]
    I --> J[Return to waiting queue]
    J --> F
```

Instead of permanently dedicating a drone group to each character, the simulator allocates drones to the lit pixels of incoming glyphs. Drones move from right to left through the display and return to their waiting lanes for reuse.

- **Native display column:** one column of a seven-row glyph.
- **Queue allocation:** each line has its own waiting lanes, with drones organized by glyph row.
- **Capacity planning:** estimates three drones per native display column on average, then checks exact glyph demand before admission.
- **Message playback:** supports recent messages globally, recent messages per user, and messages from selected users.
- **Continuous movement:** interpolates scrolling between logical column admissions rather than stopping at every column boundary.

## Project Structure

```text
rlsms/
├── CMakeLists.txt
├── main.cpp
├── drone_font_clean.csv
├── include/
├── src/
│   ├── Runner.cpp
│   ├── MyCamera.cpp
│   ├── Drone.cpp
│   ├── DroneSwarm.cpp
│   ├── DroneDisplayLayout.cpp
│   ├── MessageTicker.cpp
│   └── MessageTickerImGui.cpp
├── resources/
│   └── shaders/
└── tests/
    ├── DroneDisplayLayoutTests.cpp
    ├── DroneMotionTests.cpp
    ├── DroneQueueTests.cpp
    └── MessageTickerTests.cpp
```

| Component | Responsibility |
| --- | --- |
| Runner | Application lifecycle, graphics, input, and messaging interface |
| MyCamera | 3D camera initialization and access |
| Drone | Individual drone state, movement, waypoints, and display color |
| DroneSwarm | Fleet management, physical glyph formation, queue routing, message storage, and proximity validation |
| DroneDisplayLayout | Display capacity and exact glyph reservation calculations |
| MessageTicker | Deterministic message selection, reel caching, timing, and typing presence |
| MessageTickerImGui | Rendering the ticker through Dear ImGui |

## Automated Testing

The project includes four CTest targets. After building, copy the font into the test working directory and run:

```bash
cmake -E copy drone_font_clean.csv build/drone_font_clean.csv
ctest --test-dir build --output-on-failure
```

| Test | Coverage |
| --- | --- |
| `message_ticker_tests` | Chronological selection, caching, scrolling timing, and typing state |
| `drone_display_layout_tests` | Capacity, auto-fit width, and glyph reservations |
| `drone_queue_tests` | Drone conservation, row allocation, multiline display, glyph spacing, and typing-to-playback transitions |
| `drone_motion_tests` | Staggered landing, ingress staging, and continuous target movement |

## Research Scope

This project focuses on real-time interactive aerial messaging, display legibility, drone reuse, and formation transitions. It is a software simulator rather than a flight-control system for physical drones. The proximity and placement checks provide simulation diagnostics; they do not certify real-world collision safety.

## Dependencies

- [raylib](https://github.com/raysan5/raylib)
- [Dear ImGui](https://github.com/ocornut/imgui)
- [rlImGui](https://github.com/raylib-extras/rlImGui)

## Author

Chang Oh
