#include "raylib.h"
#include "Drones.hpp"
#include "Settings.hpp"

void HandlePicking()
{   // clicking sphere with ray and camera

    // checks for button press
    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;

    // allows 2D mouse position into 3D world view
    ray = GetScreenToWorldRay(GetMousePosition(), camera.GetCamera());

    float radius = spacing / 6;

    // resets all drone selection
    for (Drones& drone : drones)
    {
        drone.selected = false;
    }

    // check for drone collisions
    for (Drones& drone : drones)
    {
        RayCollision collision = GetRayCollisionSphere(ray, drone.position, radius * 3);    // radius = .25 for drone, radius * 3 for collision detection

        if (collision.hit)
        {
            drone.selected = true;
            break; // only need to find one, after that stop
        }
    }
}

void CreateDrones(int size, int gridX, int gridZ)
{   // creates the initial drone vector with default values
    // *drones are not drawn here
    drones.clear(); // clears vector memory
    int count = 0;
    // Because original position of the Model and ModelWires are located
    // on the grid vertices, move every drone to the center of a grid cell.
    // Y is raised by the sphere radius so it sits tangent on the plane.
    float radius = spacing / 2;
    for (int x = 0; x < gridX && count < size; x++)
    {
        for (int z = 0; z < gridZ && count < size; z++)
        {
            Drones drone;
            drone.position = {(x * spacing) + (spacing / 2),radius,(z * spacing) + (spacing / 2)};
            drone.selected = false; // by default not selected
            drones.push_back(drone);
            count++;
        }
    }
}

void DrawDrones() { // Draws the drones and wires every frame
    for (Drones& drone : drones) {
        DrawModel(sphereModel, drone.position, 1, drone.selected? GREEN : ORANGE);
        DrawModelWires(sphereModel, drone.position, 3, drone.selected? GREEN : RED);
    }
}