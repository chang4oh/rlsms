/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Settings.hpp
 *  Last Update: 7/07/26
 *  Description: help set values on precompiler
 *               and reduce clutter on other files
 */

#pragma once    // header file included only once
#include <vector>
#include "CameraControl.hpp"
#include "Drones.hpp"


constexpr int FONT_NORMAL  = 50;    // normal font size
constexpr int WINDOW_WIDTH = 1600;  // initial window width
constexpr int WINDOW_HEIGHT = 900;  // initial window height
// constexpr is automatically inline; inline prevents multiple defined error
// CAMERA
inline CameraControl camera;   // initialize camera
inline bool tabPressed = false; // toggle cursor
// DRONE
inline std::vector<Drones> drones;

inline int slices = 16;        // sphere
inline int gridSize = 20;
inline float spacing = 1.5f;   // grid spacing, drone collision detection radius, drone radius
inline Mesh sphereMesh = {};
inline Model sphereModel = {};
// Picking
inline Ray ray = { 0 };                    // Picking line ray
inline RayCollision collision = { 0 };     // Ray collision hit info

// END DRONE