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
    drones.reserve(total);  // reserves drone memory to this capacity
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
                {(x * spacing) + (spacing / 2),radius,(z * spacing) + (spacing / 2)}, false
            };
            drones.push_back(drone);    // add the drone struct to drones vector array
            count++;    // increase count
        }
    }
}

void DrawDrones() {
    // 4x4 matrix,
    // std::vector<Matrix> allTransforms;  // stores transforms
    allTransforms.clear();  // clears previous transforms and prevent creating trails
    allTransforms.reserve(drones.size());

    for (Drones& drone : drones) {
        Matrix transform = MatrixTranslate(drone.position.x, drone.position.y, drone.position.z);
        allTransforms.push_back(transform);
        if (drone.selected) {
            DrawModelWires(sphereModel, drone.position, 3, WHITE); // rare (0-1 drones), not instanced
        }
    }

    matInstances.maps[MATERIAL_MAP_DIFFUSE].color = ORANGE; // drone color for instances
    // sphereMesh - raw geometry
    // material struct holds shader, maps (diffuse, specular, normal), float params[4] multiuse value
    // matInstances - material used for shader e.g. color (diffuse)
    // allTransforms.data() - Matrix pointer used for individual spheres pos
    // allTransforms.size() - how many matrices in the array
    DrawMeshInstanced(sphereMesh, matInstances, allTransforms.data(), (int)allTransforms.size());
}

void MoveDrones() {

    if (IsKeyDown(KEY_T)) {
        for (Drones& drone : drones) {
            drone.position.y += 10 * GetFrameTime();
        }
    }
    else if (IsKeyDown(KEY_G)) {
        for (Drones& drone : drones) {
            drone.position.y -= 10 * GetFrameTime();
        }
    }
}

void AnimateDrones() {
    float speed = 2.5f * GetFrameTime();
    for (int i = 0; i < totalDrones; i++) {

        drones[i].position.x = Lerp(drones[i].position.x, drones[i].targetPosition.x, speed);
        drones[i].position.y = Lerp(drones[i].position.y, drones[i].targetPosition.y, speed);
        drones[i].position.z = Lerp(drones[i].position.z, drones[i].targetPosition.z, speed);
    }
}