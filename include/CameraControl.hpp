/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: CameraControl.hpp
 *  Description: 3D camera header file
 */
#pragma once
#include "raylib.h" // for Camera3D

class CameraControl {
private:
    Camera3D camera;    // 3D camera struct
public:
    CameraControl(); // constructor - initializer

    void Update();  // update camera

    Camera3D& GetCamera();  // get camera by reference

};