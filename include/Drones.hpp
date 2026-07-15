/*  Author: Chang Oh
*  Advisor: Dr. Au
 *  File: Drones.hpp
 *  Last Update: 7/07/26
 *  Description: Drone header contains struct Drone,
 */
#pragma once

typedef struct Drones    // each Drone struct will hold the position, size, and color
{
    Vector3 position;
    bool selected;
} Drones;

void CreateDrones(int size, int gridX, int gridZ);    // initializes drones
void HandlePicking();   // allows drone selection
void DrawDrones();      // draws drone model in 3D


