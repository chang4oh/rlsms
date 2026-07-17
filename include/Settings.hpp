/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Settings.hpp
 *  Description: help set values on precompiler
 *               and reduce clutter on other files
 */

#pragma once    // header file included only once
#include <vector>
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
inline Vector3 lightPosition = {gridSize * spacing/2 ,30,gridSize * spacing/2};

// RUNNER :: DRAW DISPLAY
inline float gridWidth = 35;   // approx 3-4 col per character, 35 columns per line to represent 10 characters
inline int gridLines = 3;      // how many lines to represent
inline float gridHeight = 7 * gridLines;   // guaranteed 7 rows per line
inline float minHeight = 10 * spacing;      // height of the display
inline float angle = 45.0f * DEG2RAD; // angle of the display, 0 is vertical, DEG2RAD is degree to radians

// Toggle Display
inline bool toggle = false;

// WRITE
inline bool toggleWrite;
