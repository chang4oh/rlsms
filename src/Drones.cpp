/*  Author: Chang Oh
*  Advisor: Dr. Au
 *  File: Drones.cpp
 *  Description: allows drone creating, picking, and drawing
 */

#include "raylib.h"
#include "raymath.h"
#include "Drones.hpp"
#include "Settings.hpp"

void HandlePicking()    // allows picking drone
{
    // only allows left button click
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {

        // converts 2D mouse position into 3D ray using the camera's projection
        ray = GetScreenToWorldRay(GetMousePosition(), camera.GetCamera());

        // clears all drone selection
        for (Drones& drone : drones) drone.selected = false;

        // check for drone collisions
        for (Drones& drone : drones)
        {
            rayCollision = GetRayCollisionSphere(ray, drone.position, radius * 3);    // radius = .25 for drone, radius * 3 for collision detection
            if (rayCollision.hit) { drone.selected = true; return; } // only need to find one, after that stop
        }
    }
}

void CreateDrones(int total, int colX, int rowZ)   // initialize drones
{
    drones.clear(); // clears vector memory
    int count = 0;  // set drone count to 0
    // x and z follows by each grid which is spacing * index
    // x and z has spacing / 2 to offset onto center of cell
    // y has offset by radius to have it tangent to the ground
    for (int x = 0; x < colX; x++)
    {
        for (int z = 0; z < rowZ; z++)
        {
            if (count > total)  return; // total count met
            Drones drone { // drone struct initiated
                {(x * spacing) + (spacing / 2),radius,(z * spacing) + (spacing / 2)},
                false
            };
            drones.push_back(drone);    // add the drone struct to drones vector array
            count++;    // increase count
        }
    }
}

void DrawDrones() {
    std::vector<Matrix> unselectedTransforms;
    std::vector<Matrix> selectedTransforms;
    unselectedTransforms.reserve(drones.size());

    for (Drones& drone : drones) {
        Matrix transform = MatrixTranslate(drone.position.x, drone.position.y, drone.position.z);
        if (drone.selected) {
            selectedTransforms.push_back(transform);
            DrawModelWires(sphereModel, drone.position, 3, GREEN); // rare (0-1 drones), fine as a loop
        } else {
            unselectedTransforms.push_back(transform);
            DrawModelWires(sphereModel, drone.position, 3, RED); // rare (0-1 drones), fine as a loop

        }
    }

    if (!unselectedTransforms.empty()) {
        matInstances.maps[MATERIAL_MAP_DIFFUSE].color = ORANGE;
        DrawMeshInstanced(sphereMesh, matInstances, unselectedTransforms.data(), (int)unselectedTransforms.size());
    }
    if (!selectedTransforms.empty()) {
        matInstances.maps[MATERIAL_MAP_DIFFUSE].color = GREEN;
        DrawMeshInstanced(sphereMesh, matInstances, selectedTransforms.data(), (int)selectedTransforms.size());
    }
}