/*
 *  File: Settings.hpp
 *  Description: main runner file, orchestrates the
 *               raylib project
 */

#include "raylib.h"     // raylib general library
#include "raymath.h"    // raylib math e.g. Vector3Zero()
#define RLIGHTS_IMPLEMENTATION  // fixes the linker issue
#include "Settings.hpp" // pulls in rlights.h can't include again, windows setting
#include "Runner.hpp"   // this file's header
#include "Drones.hpp"   // config drones
#include <fstream>  // file stream   ifstream|ofstream|fstream
#include <sstream>  // string stream stringstream|istringstream|ostringstream

void Runner::Run() {

    Initialize();   // initialize variables

    // main game loop
    // de-initialize everything
    while (!WindowShouldClose()) {
        Update();
        BeginDrawing(); // set up canvas
        Draw();
        EndDrawing();
    }
    Shutdown();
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
    CreateDrones(totalDrones,totalDroneColumn,totalDroneRow);

    // Load Font
    LoadFontData();

    // load shader lighting_instancing.vs for multiple 3D objects, lighting.fs object react to light
    shader = LoadShader("resources/shaders/glsl330/lighting_instancing.vs", "resources/shaders/glsl330/lighting.fs");
    // Store Camera Position Location
    shader.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(shader, "viewPos");
    // Store Model-View-Projection Matrix convert 3D world coordinates into 2D screen coordinates to view
    shader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(shader, "mvp");
    // Store Instancing Matrix Location
    // this looks up attribute (value that change), not a uniform (const)
    shader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocationAttrib(shader, "instanceTransform");
    // ambientLoc uses CPU, access "ambient" from GPU
    // ambient light gives light to entire space
    int ambientLoc = GetShaderLocation(shader, "ambient");
    // Set shader uniform value
    // target shader, location of the uniform variable, RGBA color being passed, send data as Vector4
    SetShaderValue(shader, ambientLoc, (float[4]){ 0.2f, 0.2f, 0.2f, 1.0f }, SHADER_UNIFORM_VEC4);

    // from rlights.h to create light
    // light type, light position, light target, {0,0,0}, light color, shader
    light = CreateLight(LIGHT_DIRECTIONAL, lightPosition, Vector3Zero(), WHITE, shader);

    // inline Material matInstances;   // instances for drone
    // material struct holds shader, maps (diffuse, specular, normal), float params[4] multiuse value
    matInstances = LoadMaterialDefault(); // default base material
    matInstances.shader = shader; // bind material to shader
    matInstances.maps[MATERIAL_MAP_DIFFUSE].color = WHITE; // base tint color

    // Draw Ground
    DrawGround();



}

void Runner::Update()
{

    // CAMERA
    camera.Update();
    float cameraPos[3] = { camera.GetCamera().position.x, camera.GetCamera().position.y, camera.GetCamera().position.z };

    // UPDATE SHADER
    SetShaderValue(shader, shader.locs[SHADER_LOC_VECTOR_VIEW], cameraPos, SHADER_UNIFORM_VEC3);

    // UPDATE LIGHT
    light.position = lightPosition;     // object gives actual light position
    UpdateLightValues(shader, light);   // updates the light shader

    // --- GLOBAL CONTROLS (Works in any mode) ---

    // TOGGLES CURSOR
    if (IsKeyPressed(KEY_TAB)) {
        tabPressed = !tabPressed;
        if (tabPressed) EnableCursor();
        else DisableCursor(); // Hides and disables cursor
    }

    // Toggle typing mode
    if (IsKeyPressed(KEY_F1)) toggleWrite = !toggleWrite;

    // F2 Reset Ground Position Drone
    if (IsKeyPressed(KEY_F2)) {
        groundOffset = {0,0,0};
        AssignDroneTargets();
    }

    // F3 Reset Display Grid
    if (IsKeyPressed(KEY_F3)) {
        displayOffset = {0, 10, 0};
        displayRotation = {0, 0, 0};
        AssignDroneTargets();
    }

    // If characters are fully formed and there is text on screen
    if (IsKeyPressed(KEY_F4)) {
        // Generate a random RGB color combination
        displayLightColor = {
            (unsigned char)GetRandomValue(50, 255), // R
            (unsigned char)GetRandomValue(50, 255), // G
            (unsigned char)GetRandomValue(50, 255), // B
            255                                     // Alpha
        };
    } else {
        displayLightColor = WHITE;
        // Optional: You can set displayLightColor to a "moving" color like WHITE
        // while they are flying into position, then F4 changes it once they arrive.
    }

    // F5 Liftoff and Land
    if (IsKeyPressed(KEY_F5)) { isSwarmActive = !isSwarmActive; AssignDroneTargets(); }

    //
    // Typing Mode
    //
    if (toggleWrite) {

        // DRONE TEXT
        int key = GetCharPressed();
        bool textChanged = false;

        // Read all characters pressed this frame
        while (key > 0) {
            if ((key >= 32) && (key <= 125)) { // Valid ASCII characters
                displayText += (char)toupper(key);
                textChanged = true; // condition is met to update drone
            }
            key = GetCharPressed();
        }

        // Handle Backspace
        static float backspaceTimer = 0.0f;
        static float backspaceDelay = 0.1f; // Initial delay in seconds before repeating

        if (IsKeyPressed(KEY_BACKSPACE) && !displayText.empty())
        {
            displayText.pop_back();
            textChanged = true; // condition is met to update drone
        }

        // Handle Enter Key
        if (IsKeyPressed(KEY_ENTER) && !displayText.empty()) {
            // Check if it's not just a string of empty spaces
            if (displayText.find_first_not_of(' ') != std::string::npos) {
                rawTextHistory.push_back(displayText);
                displayText = ""; // Clear input box
                textChanged = true;
            }
        }

        // If the text changed, recalculate where the drones should fly
        if (textChanged) {
            AssignDroneTargets();
        }
    }
    // NOT IN TYPING MODE
    else {

        UpdateCamera(&camera.GetCamera(), CAMERA_FREE);

        // MOVE SUN
        if (IsKeyDown(KEY_Y)) lightPosition.y += 10.0f * GetFrameTime();
        if (IsKeyDown(KEY_H)) lightPosition.y -= 10.0f * GetFrameTime();

        // DRONE PICKING
        HandlePicking();

        // DRONE MOVING
        // MoveDrones();   // T up, G down

        // MOVE DISPLAY GRID
        // MOVE BY X-axis
        if (IsKeyDown(KEY_R)) angle += 1 * GetFrameTime();
        if (IsKeyDown(KEY_F)) angle -= 1 * GetFrameTime();

        // Flag to track if we need to recalculate drone targets this frame
        bool displayChanged = false;
        bool groundChanged = false;

        // MOVE DISPLAY GRID POSITION (X, Y, Z)
        if (IsKeyDown(KEY_UP))    { displayOffset.y += 10.0f * GetFrameTime(); displayChanged = true; }
        if (IsKeyDown(KEY_DOWN))  { displayOffset.y -= 10.0f * GetFrameTime(); displayChanged = true; }
        if (IsKeyDown(KEY_RIGHT)) { displayOffset.x += 10.0f * GetFrameTime(); displayChanged = true; }
        if (IsKeyDown(KEY_LEFT))  { displayOffset.x -= 10.0f * GetFrameTime(); displayChanged = true; }
        if (IsKeyDown(KEY_O))     { displayOffset.z += 10.0f * GetFrameTime(); displayChanged = true; } // Pos Z
        if (IsKeyDown(KEY_L))     { displayOffset.z -= 10.0f * GetFrameTime(); displayChanged = true; }

        // ROTATE DISPLAY GRID (Pitch, Yaw, Roll)
        if (IsKeyDown(KEY_R)) { displayRotation.x += 1.0f * GetFrameTime(); displayChanged = true; } // Pitch
        if (IsKeyDown(KEY_F)) { displayRotation.x -= 1.0f * GetFrameTime(); displayChanged = true; }

        // Changed from Q/E to U/J to prevent Raylib camera conflict
        if (IsKeyDown(KEY_U)) { displayRotation.y += 1.0f * GetFrameTime(); displayChanged = true; } // Yaw
        if (IsKeyDown(KEY_J)) { displayRotation.y -= 1.0f * GetFrameTime(); displayChanged = true; }

        // if (IsKeyDown(KEY_C)) { displayRotation.z += 1.0f * GetFrameTime(); displayChanged = true; } // Roll
        // if (IsKeyDown(KEY_V)) { displayRotation.z -= 1.0f * GetFrameTime(); displayChanged = true; }

        // If the grid was moved or rotated, update the physical drones to match
        if (displayChanged) {
            AssignDroneTargets();
        }



        // DRONE COUNT CONTROL (- and = keys)
              // Drone Light Spread Controls (, and .)
        if (IsKeyDown(KEY_PERIOD)) lightSpread += 1.0f * GetFrameTime();
        if (IsKeyDown(KEY_COMMA) && lightSpread > 0.1f) lightSpread -= 1.0f * GetFrameTime();

        // Display Width Controls ([ and ])
        if (IsKeyPressed(KEY_RIGHT_BRACKET)) { gridWidth += 5; AssignDroneTargets(); }
        if (IsKeyPressed(KEY_LEFT_BRACKET) && gridWidth > 10) { gridWidth -= 5; AssignDroneTargets(); }

        // Display Lines Controls (Page Up / Page Down)
        if (IsKeyPressed(KEY_PAGE_UP)) { gridLines++; AssignDroneTargets(); }
        if (IsKeyPressed(KEY_PAGE_DOWN) && gridLines > 1) { gridLines--; AssignDroneTargets(); }

        // Drone Count Controls (- and =)
        if (IsKeyPressed(KEY_EQUAL)) {
            totalDroneRow++;
            totalDrones = totalDroneColumn * totalDroneRow;
            CreateDrones(totalDrones, totalDroneColumn, totalDroneRow);
            AssignDroneTargets();
        }
        if (IsKeyPressed(KEY_MINUS) && totalDroneRow > 1) {
            totalDroneRow--;
            totalDrones = totalDroneColumn * totalDroneRow;
            CreateDrones(totalDrones, totalDroneColumn, totalDroneRow);
            AssignDroneTargets();
        }

        // GROUND POSITION CONTROL (Z, X, B, N, M, Comma)
        if (IsKeyDown(KEY_Z)) { groundOffset.x -= 10.0f * GetFrameTime(); groundChanged = true; }
        if (IsKeyDown(KEY_X)) { groundOffset.x += 10.0f * GetFrameTime(); groundChanged = true; }
        // if (IsKeyDown(KEY_B)) { groundOffset.y -= 10.0f * GetFrameTime(); groundChanged = true; }
        // if (IsKeyDown(KEY_N)) { groundOffset.y += 10.0f * GetFrameTime(); groundChanged = true; }
        if (IsKeyDown(KEY_C)) { groundOffset.z -= 10.0f * GetFrameTime(); groundChanged = true; }   // originally M
        if (IsKeyDown(KEY_V)) { groundOffset.z += 10.0f * GetFrameTime(); groundChanged = true; }   // originally comma

        // Apply spatial changes
        if (displayChanged || groundChanged) {
            AssignDroneTargets();
        }

        // LIGHTS CONTROL (Spacebar cycles colors when all grounded)
        bool allLanded = true;
        for (const auto& drone : drones) {
            // Check if distance between current pos and home pos + offset is extremely small
            Vector3 targetHome = {
                drone.homePosition.x + groundOffset.x,
                drone.homePosition.y + groundOffset.y,
                drone.homePosition.z + groundOffset.z
            };

            if (Vector3Distance(drone.position, targetHome) > 0.5f) {
                allLanded = false;
                break;
            }
        }

        // DISPLAY DRONES COLOR CONTROL (F4)
        bool displayComplete = true;

        // Check if all active display drones have reached their targets
        for (int i = 0; i < activeDroneCount; i++) {
            if (Vector3Distance(drones[i].position, drones[i].targetPosition) > 0.5f) {
                displayComplete = false;
                break;
            }
        }

        // Note: If you mutate displayRotation or displayOffset while text is active,
        // make sure to call AssignDroneTargets() to update the physical drones.

    }

    // THE ANIMATION LOOP
    AnimateDrones();


}

void Runner::Draw() {

    // COLOR OF BACKGROUND
    ClearBackground(DARKGRAY);
    // 3D UI
    BeginMode3D(camera.GetCamera());    // ADD CAMERA

    DrawSphere(lightPosition, 2, YELLOW);   // Sun light
    DrawGround();   // custom grid + square ground + adjusted position
    DrawDisplay();
    DrawDrones();

    EndMode3D();    // END OF 3D UI

    HUD();
}

void Runner::Shutdown() {
    // de-initialization
    UnloadShader(shader);
    UnloadModel(sphereModel);

    CloseWindow();  // closes window
}

/*
     *
     ***************** Other Methods ******************
     *
*/
void Runner::HUD()
{
    const int x = 10;
    int y = 10;
    const int line = FONT_NORMAL + 5;
    Color FONT_COLOR = WHITE;

    DrawText(TextFormat("FPS: %i", GetFPS()), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("SMS Builder", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("TAB - Hide Cursor", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F11 - Toggle Fullscreen", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F1 - Toggle Write Mode", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F2 - Reset Ground ", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F3 - Reset Display Grid", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F4 - Change Drone Color", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F5 - Toggle Lift/Land Drones", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("F6 - ", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("R / F - Rotate Display (X Axis)", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("U / J - Rotate Display (Y Axis)", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("T / G - Move Drone", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("Y / H - Move Sun", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(". / , - Increase / Decrease Light Spread", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("[ / ] - Decrease / Increase Display Width", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("Page Up / Down - Move Display Line", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("- / = - Decrease / Increase Drone Count", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Drone Count : %d", totalDrones), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Grid        : %d Rows x %d Columns", totalDroneRow, totalDroneColumn), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Camera Position : X %.2f  Y %.2f  Z %.2f", camera.GetCamera().position.x, camera.GetCamera().position.y, camera.GetCamera().position.z),
        x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Camera Target   : X %.2f  Y %.2f  Z %.2f", camera.GetCamera().target.x, camera.GetCamera().target.y, camera.GetCamera().target.z),
        x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Mode : %s", toggleWrite ? "Write" : "No Write"),
             x, y, FONT_NORMAL, WHITE); y += line;
    DrawText(TextFormat("Display : %s", displayText.c_str()),
             x, y, FONT_NORMAL, WHITE); y += line;
    if (rayCollision.hit)
        DrawText("BOX SELECTED", (WINDOW_WIDTH - MeasureText("BOX SELECTED", 30)) / 2,
            (int)(WINDOW_HEIGHT * 0.1f), 30, GREEN);

}

void Runner::DrawGround() {
    // Draw a plane, centerPos meaning pos at center of plane,
    // so half - half are neg and pos
    // -0.01 on y to prevent DrawPlane and DrawGrid collisions

    // centerPos is now starting from 0,0,0 as the bottomright starting point
    // because centerPos, is center by default, I moved the center to bottomright

    // DRAWPLANE and CUSTOM DRAWGRID
    DrawPlane({gridSize * spacing/2 ,-0.01,gridSize * spacing/2}, {gridSize * spacing,gridSize * spacing}, DARKGREEN);
    // DrawModel(groundModel, {gridSize * spacing/2 ,-0.01,gridSize * spacing/2}, 1.0f, WHITE); // if using shader


    // DrawGrid(gridSize, spacing);
    // The problem with DrawGrid is that by default has centerPos
    // However, I have moved the centerPos to bottom right vertex
    // the only way I could modify DrawGrid is by creating Custom Grid
    for (int j = 0; j < gridSize + 1; j++) {
        DrawLine3D({j*spacing, 0, 0}, {j*spacing, 0, gridSize*spacing}, WHITE);
        DrawLine3D({0, 0, j*spacing}, {gridSize*spacing, 0, j*spacing}, WHITE);
    }
}

void Runner::DrawDisplay() {
    Matrix transform = GetDisplayTransform();

    // Columns
    for (int i = 0; i < gridWidth + 1; i++) {
        // Define line from bottom to top on a flat 2D local plane
        Vector3 startLocal = { spacing * i, 0.0f, 0.0f };
        Vector3 endLocal = { spacing * i, spacing * gridHeight, 0.0f };

        // Transform into 3D world space
        Vector3 startWorld = Vector3Transform(startLocal, transform);
        Vector3 endWorld = Vector3Transform(endLocal, transform);

        DrawLine3D(startWorld, endWorld, BLACK);
    }

    // Rows
    for (int j = 0; j < gridHeight + 1; j++) {
        // Define line from left to right on a flat 2D local plane
        Vector3 startLocal = { 0.0f, spacing * j, 0.0f };
        Vector3 endLocal = { gridWidth * spacing, spacing * j, 0.0f };

        // Transform into 3D world space
        Vector3 startWorld = Vector3Transform(startLocal, transform);
        Vector3 endWorld = Vector3Transform(endLocal, transform);

        DrawLine3D(startWorld, endWorld, BLACK);
    }
}


