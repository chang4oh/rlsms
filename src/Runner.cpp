/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Settings.hpp
 *  Last Update: 7/07/26
 *  Description: main runner file, orchestrates the
 *               raylib project
 */

#include "Runner.hpp"
#include "Settings.hpp"
#include "raylib.h"

void Runner::Run() {

    Initialize();   // initialize variables

    // main game loop
    while (!WindowShouldClose()) {
        Update();

        BeginDrawing(); // set up canvas
        Draw();
        EndDrawing();
    }
    // de-initialize everything
    Shutdown();
}

void Runner::HUD() {
    // 2D UI
    // (optional) place before 3D UI to have it appear behind 3D UI
    const char* currentFPS = TextFormat("FPS: %i", GetFPS());
    DrawText(currentFPS, 10, 0, FONT_NORMAL, RAYWHITE);
    DrawText("SMS Builder | TAB to toggle cursor ", 10, 50, FONT_NORMAL, RAYWHITE);
    if (collision.hit) DrawText("BOX SELECTED", (WINDOW_WIDTH - MeasureText("BOX SELECTED", 30))/2, (int)(WINDOW_HEIGHT*0.1f), 30, GREEN);
}

void Runner::DrawGround() {
    // Draw a plane, centerPos meaning pos at center of plane,
    // so half - half are neg and pos
    // -0.01 on y to prevent DrawPlane and DrawGrid collisions

    // centerPos is now starting from 0,0,0 as the bottomright starting point
    // because centerPos, is center by default, I moved the center to bottomright

    // DRAWPLANE and CUSTOM DRAWGRID
    DrawPlane({gridSize * spacing/2 ,-0.01,gridSize * spacing/2}, {gridSize * spacing,gridSize * spacing}, DARKGREEN);
    // DrawGrid(gridSize, spacing);
    // The problem with DrawGrid is that by default has centerPos
    // However, I have moved the centerPos to bottom right vertex
    // the only way I could modify DrawGrid is by creating Custom Grid
    for (int j = 0; j < gridSize + 1; j++) {
        DrawLine3D({j*spacing, 0, 0}, {j*spacing, 0, gridSize*spacing}, WHITE);
        DrawLine3D({0, 0, j*spacing}, {gridSize*spacing, 0, j*spacing}, WHITE);
    }
}

void Runner::Initialize() {
    // flags
    SetConfigFlags( FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);  // smooth line | vsync | resizable
    // initialization
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "SMS");
    // FPS, setback if VSYNC fails
    SetTargetFPS(60);
    // create Drone Mesh
    // 3D mesh defines shape, surface - (vertices, edges, faces)
    sphereMesh = GenMeshSphere(spacing/6, slices, slices);
    // create Drone Model
    // model holds mesh, material - (appearance, colors, shaders), animation
    sphereModel = LoadModelFromMesh(sphereMesh);
    // give Drone Model a material color
    // material map diffuse color is the base color
    // there are many other texture maps e.g. roughness (surface), ambient (shadow), specular (shine), alpha (visibility)
    sphereModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    // CREATE DRONE ON GRID
    CreateDrones(44,10,10);
}

void Runner::Update()
{
    camera.Update();

    // TOGGLES CURSOR
    if (IsKeyPressed(KEY_TAB)) {
        tabPressed = !tabPressed;
        if (tabPressed) EnableCursor();
        else DisableCursor(); // Hides and disables cursor
    }

    HandleMousePicking();
}

void Runner::HandleMousePicking()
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
        RayCollision collision = GetRayCollisionSphere(ray, drone.position, radius * 3);    // radius .25 for drone, .75 for collision detection

        if (collision.hit)
        {
            drone.selected = true;
            break; // only need to find one, after that stop
        }
    }
}

void Runner::CreateDrones(int size, int gridX, int gridZ)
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

void Runner::DrawDrones() { // Draws the drones and wires every frame
    for (Drones& drone : drones) {
        DrawModel(sphereModel, drone.position, 1, drone.selected? GREEN : ORANGE);
        DrawModelWires(sphereModel, drone.position, 3, drone.selected? GREEN : RED);
    }
}

void Runner::Draw() {
    // COLOR OF BACKGROUND
    ClearBackground(DARKGRAY);

    // 3D UI
    BeginMode3D(camera.GetCamera());    // ADD CAMERA

        DrawGround();   // custom grid + square ground + adjusted position
        DrawDrones();

    EndMode3D();    // END OF 3D UI

    HUD();
}

void Runner::Shutdown() {
    // de-initialization
    CloseWindow();  // closes window
}