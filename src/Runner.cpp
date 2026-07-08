#include "Runner.hpp"
#include "Settings.hpp"
#include "raylib.h"

void Runner::Run() {

    // flags
    SetConfigFlags( FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);  // smooth line | vsync | resizable
    // initialization
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "SMS");
    SetTargetFPS(60);

    Vector2 ballPos = {(float)WINDOW_WIDTH/2,  (float)WINDOW_HEIGHT/2};
    Vector2 ballPosCursor = {(float)WINDOW_WIDTH/2,  (float)WINDOW_HEIGHT/2};
    Color ballColor = {255, 255, 255, 255};
    Color ballColorCursor = {0, 255, 255, 255};
    Vector2 cursor = GetMousePosition();

    // main game loop
    while (!WindowShouldClose()) {
        BeginDrawing(); // set up canvas
        // update

        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            ballColor = BLUE;
            HideCursor();
            if (IsKeyDown(KEY_RIGHT)) ballPos.x += 10;
            if (IsKeyDown(KEY_LEFT)) ballPos.x -= 10;
            if (IsKeyDown(KEY_UP)) ballPos.y -= 10;
            if (IsKeyDown(KEY_DOWN)) ballPos.y += 10;
        } else {
            ballColor = {0, 0, 0};
            ShowCursor();
        }
        cursor = GetMousePosition();
        ballPosCursor = cursor;

        // draw
        ClearBackground(LIGHTGRAY);
        const char* currentFPS = TextFormat("FPS: %i", GetFPS());
        DrawText(currentFPS, 10, 0, FONT_NORMAL, RAYWHITE);
        DrawText("HELLO WORLD", 10, 50, FONT_NORMAL, RAYWHITE);
        DrawCircleV(ballPos, 50, ballColor);
        DrawCircleV(ballPosCursor, 50, ballColorCursor);


        EndDrawing();
    }

    // de-initialization
    CloseWindow();  // closes window
}