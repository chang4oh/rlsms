/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Runner.hpp
 *  Last Update: 7/07/26
 *  Description: header for runner file
 */

#pragma once
#include "raylib.h"
#include "CameraControl.hpp"
#include <vector>

typedef struct Drones    // each Drone struct will hold the position, size, and color
{
        Vector3 position;
        bool selected;
} Drones;
class Runner
{
public:
        void Run();

private:
        // RUNNER
        void Initialize(); // Pre Game Loop
        void Update();  // Game loop
        void Draw(); // Game loop && BeginDrawing() - EndDrawing()
        void Shutdown(); // Post Game Loop
        // Initialize
        void CreateDrones(int size, int gridX, int gridZ);
        // Update
        void HandleMousePicking();
        // Draw
        void DrawGround();
        void DrawDrones();
        void HUD(); // Game loop && BeginDrawing() - EndDrawing()

        int slices = 16;        // sphere
        int gridSize = 20;
        float spacing = 1.5f;   // grid spacing, drone collision detection radius, drone radius
        Mesh sphereMesh = {};
        Model sphereModel = {};

        // CAMERA
        CameraControl camera;
        bool tabPressed = false;        // toggle cursor

        // PICKING
        Ray ray = { 0 };                    // Picking line ray
        RayCollision collision = { 0 };     // Ray collision hit info

        std::vector<Drones> drones;
};