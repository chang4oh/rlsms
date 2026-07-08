/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Runner.hpp
 *  Last Update: 7/07/26
 *  Description: header for runner file
 */

#pragma once
#include "raylib.h"
#include "CameraControl.hpp"

class Runner
{
public:
        void Run();

private:
        void Initialize();
        void Update();
        void Draw();
        void Shutdown();
        // camera object
        CameraControl camera;
};