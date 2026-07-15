/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Settings.hpp
 *  Last Update: 7/07/26
 *  Description: main runner file, orchestrates the
 *               raylib project
 */

#include "raylib.h"
#include "Runner.hpp"   // this file's header
#include "Drones.hpp"   // config drones
#include "Settings.hpp" // windows setting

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

    HandlePicking();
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