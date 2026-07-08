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
        Draw();
    }
    // de-initialize everything
    Shutdown();
}

void Runner::Initialize() {
    // flags
    SetConfigFlags( FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);  // smooth line | vsync | resizable
    // initialization
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "SMS");

    SetTargetFPS(60);

    ballPos = {
        WINDOW_WIDTH / 2.0f,
        WINDOW_HEIGHT / 2.0f
    };

    ballPosCursor = ballPos;

    ballColor = WHITE;
    ballColorCursor = SKYBLUE;
}

void Runner::Update()
{
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT))
    {
        ballColor = BLUE;
        HideCursor();
        if (IsKeyDown(KEY_RIGHT)) ballPos.x += 10;
        if (IsKeyDown(KEY_LEFT)) ballPos.x -= 10;
        if (IsKeyDown(KEY_UP)) ballPos.y -= 10;
        if (IsKeyDown(KEY_DOWN)) ballPos.y += 10;
    }
    else
    {
        ballColor = BLACK;
        ShowCursor();
    }
    ballPosCursor = GetMousePosition();
}

void Runner::Draw() {
    BeginDrawing(); // set up canvas
    // draw
    ClearBackground(LIGHTGRAY);
    const char* currentFPS = TextFormat("FPS: %i", GetFPS());
    DrawText(currentFPS, 10, 0, FONT_NORMAL, RAYWHITE);
    DrawText("HELLO WORLD", 10, 50, FONT_NORMAL, RAYWHITE);
    // DrawCircleV(ballPos, 50, ballColor);
    // DrawCircleV(ballPosCursor, 50, ballColorCursor);
    DrawCircle3D( Vector3 {WINDOW_WIDTH/2,0,0}, 50, Vector3 {0, 0,0}, 0, PURPLE );

    DrawRectangle(0,0, WINDOW_WIDTH, WINDOW_HEIGHT, GREEN);

    EndDrawing();
}
void Runner::Shutdown() {
    // de-initialization
    CloseWindow();  // closes window
}