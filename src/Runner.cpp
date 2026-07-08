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

void Runner::Initialize() {
    // flags
    SetConfigFlags( FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);  // smooth line | vsync | resizable
    // initialization
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "SMS");
    // FPS, setback if VSYNC fails
    SetTargetFPS(60);

}

void Runner::Update()
{
    camera.Update();
}

void Runner::Draw() {
    // 2D direct view
    ClearBackground(LIGHTGRAY);
    const char* currentFPS = TextFormat("FPS: %i", GetFPS());
    DrawText(currentFPS, 10, 0, FONT_NORMAL, RAYWHITE);
    DrawText("SMS Builder", 10, 50, FONT_NORMAL, RAYWHITE);

    // Camera View 3D
    BeginMode3D(camera.GetCamera());    // uses camera
        DrawGrid(20, 1.0f);
        DrawPlane({0,0,0}, {20,20}, DARKGREEN); // Draw a plane XZ, centerPos meaning pos at center of plane
        DrawSphere({0,1,0}, 1.0f, RED); // centerPos y is 1, meaning sphere will be tangent to the plane
    EndMode3D();
}
void Runner::Shutdown() {
    // de-initialization
    CloseWindow();  // closes window
}