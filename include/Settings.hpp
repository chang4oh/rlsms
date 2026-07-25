/*
 *  File: Settings.hpp
 *  Description: help set values on precompiler
 *               and reduce clutter on other files
 */

#pragma once    // header file included only once
#include <vector>
#include <string>
#include "MyCamera.hpp"
#include "Drones.hpp"
#include "raylib.h"
#include "rlights.h"    // access to light, CreateLight(), UpdateLightValues()
// constexpr is automatically inline; inline prevents multiple defined error


// WINDOW
constexpr int FONT_NORMAL  = 32;    // normal font size
constexpr int WINDOW_WIDTH = 1920;  // initial window width
constexpr int WINDOW_HEIGHT = 1080;  // initial window height
// CAMERA
inline MyCamera camera;   // initialize camera
inline bool tabPressed = false; // toggle cursor
// DRONE
inline std::vector<Drones> drones;  // array of struct drones
inline int totalDrones = 100;
inline int totalDroneRow = 10;
inline int totalDroneColumn = 10;

inline int slices = 6;        // sphere
inline int gridSize = 35;
inline float radius = .25; // 1/6 of spacing
inline float spacing = 1.5f;   // grid spacing, drone collision detection radius, drone radius
inline Mesh sphereMesh = {};
inline Model sphereModel = {};

inline std::vector<Matrix> allTransforms;  // stores transforms

// DRONE PICKING
inline Ray ray = { 0 };                    // Picking line ray
inline RayCollision rayCollision;     // Ray collision hit info

// SHADER
inline Shader shader;   // shader for drone
inline Light light; // create light
inline Material matInstances;   // instances for drone

// LIGHT
inline Vector3 lightPosition = {gridSize * spacing/2 ,60,gridSize * spacing/2};

// RUNNER :: DRAW DISPLAY
inline float gridWidth = 35;   // approx 3-4 col per character, 35 columns per line to represent 10 characters
inline float gridHeight = 7 * gridLines;   // guaranteed 7 rows per line
inline float minHeight = 10 * spacing;      // height of the display
inline float angle = 45.0f * DEG2RAD; // angle of the display, 0 is vertical, DEG2RAD is degree to radians

// WRITE
inline bool toggleWrite = true;

// 3D positioning settings
inline Vector3 groundOffset = { 0.0f, 0.0f, 0.0f };      // Ground drone starting position
inline Vector3 displayOffset = { 0.0f, 10.0f, 0.0f };    // Replaces minHeight
inline Vector3 displayRotation = { 0.0f, 0.0f, 0.0f };   // Replaces angle (Pitch, Yaw, Roll in radians)

// Generates a matrix that applies your XYZ rotation, then moves it to your XYZ offset
// MatrixRotateXYZ(), MatrixTranslate(x, y, z)
inline Matrix GetDisplayTransform() {
    Matrix rot = MatrixRotateXYZ(displayRotation);
    Matrix trans = MatrixTranslate(displayOffset.x, displayOffset.y, displayOffset.z);
    return MatrixMultiply(rot, trans);
}

// Swarm State & Speeds
extern bool isSwarmActive;
extern float speedLiftoff;
extern float speedFlight;
extern float speedLanding;

// Multi-line Display Settings
extern std::vector<std::string> displayHistory;
extern int maxDisplayLines;       // Total lines (including input line)
extern int maxDisplayColumns;     // How many character columns before word-wrap
extern float lineVerticalSpacing; // Spacing between lines

// Swarm & Light Settings
extern bool isSwarmActive;
extern float lightSpread; // Controls LED sphere size/spread

// Dynamic Text Settings
extern std::vector<std::string> rawTextHistory; // Stores actual pressed enter strings
extern int gridLines; // Max lines to display vertically

// Initialize these new globals at the top of the file
inline int activeDroneLimit = 0; // Starts at 0 (all grounded)
inline Color currentLightColor = ORANGE;