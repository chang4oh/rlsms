/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: CameraControl.hpp
 *  Last Update: 7/07/26
 *  Description: 3D camera header file
 */
#pragma once

#include "raylib.h"

class CameraControl {
private:
    // defines 3D Camera view, see .cpp
    Camera3D camera;
public:
    CameraControl(); // constructor - initializer

    void Update();  // update camera

    Camera3D& GetCamera();  // get camera by reference

};

// // Camera, defines position/orientation in 3d space
// typedef struct Camera3D {
//     Vector3 position;       // Camera position
//     Vector3 target;         // Camera target it looks-at
//     Vector3 up;             // Camera up vector (rotation over its axis)
//     float fovy;             // Camera field-of-view aperture in Y (degrees) in perspective, used as near plane height in world units in orthographic
//     int projection;         // Camera projection: CAMERA_PERSPECTIVE or CAMERA_ORTHOGRAPHIC
// } Camera3D;