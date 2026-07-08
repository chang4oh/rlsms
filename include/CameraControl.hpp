/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: CameraControl.hpp
 *  Last Update: 7/07/26
 *  Description: 3D camera header file
 */
#pragma once

#include "raylib.h"

class CameraControl {
public:
    CameraControl(); // constructor - initializer

    void Update();  // update camera

    Camera3D& GetCamera();  // get camera by reference

private:
    // defines 3D Camera view, see .cpp
    Camera3D camera;
};