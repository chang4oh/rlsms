/*  Author: Chang Oh
*  Advisor: Dr. Au
 *  File: Drones.hpp
 *  Description: Drone header contains struct Drone,
 */
#pragma once

typedef struct Drones    // each Drone struct will hold the position, size, and color
{
    Vector3 position;
    Vector3 targetPosition;
    bool selected;

} Drones;

void CreateDrones(int total, int colX, int rowZ);    // initializes drones
void HandlePicking();   // allows drone selection
void DrawDrones();      // draws drone model in 3D
void MoveDrones();      // allows to move drones

