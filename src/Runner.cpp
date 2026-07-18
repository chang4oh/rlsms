/*  Author: Chang Oh
 *  Advisor: Dr. Au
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

    // TOGGLES CURSOR
    if (IsKeyPressed(KEY_TAB)) {
        tabPressed = !tabPressed;
        if (tabPressed) EnableCursor();
        else DisableCursor(); // Hides and disables cursor
    }
    // Toggle typing mode
    if (IsKeyPressed(KEY_F1)) toggleWrite = !toggleWrite;

    // if typing is true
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
        if (IsKeyDown(KEY_BACKSPACE))
        {
            backspaceTimer += GetFrameTime();

            if (backspaceTimer >= backspaceDelay)
            {
                if (!displayText.empty())
                    displayText.pop_back();

                backspaceTimer = 0;
            }
        }
        else
        {
            backspaceTimer = 0;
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
        MoveDrones();   // T up, G down

        // MOVE DISPLAY GRID
        // MOVE BY X-axis
        if (IsKeyDown(KEY_R)) angle += 1 * GetFrameTime();
        if (IsKeyDown(KEY_F)) angle -= 1 * GetFrameTime();

        // TOGGLE FULL SCREEN, library function
        if (IsKeyPressed(KEY_F11)) ToggleFullscreen();

    }

    // THE ANIMATION LOOP
    AnimateDrones();


}

void Runner::Draw() {

    // COLOR OF BACKGROUND
    ClearBackground(DARKGRAY);
    // 3D UI
    BeginMode3D(camera.GetCamera());    // ADD CAMERA

    DrawSphere(lightPosition, 3, YELLOW);   // Sun light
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
void Runner::HUD() {
    // 2D UI
    // (optional) place before 3D UI to have it appear behind 3D UI
    const char* currentFPS = TextFormat("FPS: %i", GetFPS());
    DrawText(currentFPS, 10, 10, FONT_NORMAL, RAYWHITE);
    DrawText("SMS Builder | TAB to hide cursor | F11 to Fullscreen | F1 to Write Mode", 10, 50, FONT_NORMAL, RAYWHITE);
    DrawText("R/F X-axis rotate | T/G Move Drone | Y/H Move Sun ", 10, 90, FONT_NORMAL, RAYWHITE);DrawText(
    TextFormat("Drone Count: %d | %d row by %d column | Cam Pos X: %.2f, Y: %.2f, Z: %.2f | Cam Target X: %.2f, Y: %.2f, Z: %.2f",
        totalDrones, totalDroneRow, totalDroneColumn,
        camera.GetCamera().position.x,
        camera.GetCamera().position.y,
        camera.GetCamera().position.z,
        camera.GetCamera().target.x,
        camera.GetCamera().target.y,
        camera.GetCamera().target.z),
    10, 130, FONT_NORMAL, RAYWHITE);
    DrawText(TextFormat("Mode: %s | Display Text: %s", toggleWrite? "Write" : "No Write", displayText.c_str()), 10, 170, FONT_NORMAL, GREEN);
    if (rayCollision.hit) DrawText("BOX SELECTED", (WINDOW_WIDTH - MeasureText("BOX SELECTED", 30))/2, (int)(WINDOW_HEIGHT*0.1f), 30, GREEN);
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
    // float gridWidth = 35;   // approx 3-4 col per character, 35 columns per line to represent 10 characters
    // int gridLines = 1;      // how many lines to represent
    // float gridHeight = 7 * gridLines;   // guaranteed 7 rows per line
    // float minHeight = 10 * spacing;      // height of the display
    // float angle = 45.0f * DEG2RAD; // angle of the display, 0 is vertical, DEG2RAD is degree to radians

    // x and y is like 2D vertical plane, but to add angle need z
    // columns
    for (int i = 0; i < gridWidth+1; i++) {
        float length = spacing * gridHeight;
        float topY = minHeight + length * cos(angle);
        float topZ = length * sin(angle);

        DrawLine3D(
            {spacing * i, minHeight, 0},
            {spacing * i, topY, topZ},
            WHITE);
    }
    // rows
    for (int j = 0; j < gridHeight+1; j++) {
        float length = spacing * j; // how high up
        float rowY = minHeight + length * cos(angle);
        float rowZ = length * sin(angle);

        DrawLine3D(
            {0, rowY, rowZ},
            {gridWidth * spacing, rowY, rowZ},
            WHITE);
    }

    // e.g. on an 30 deg angle on a vertical plane
    // the adjacent to that angle is Y
    // CAH - cosine for Y
    // opposite side to that angle is X
    // SOH - sine for Z
    // nothing happens on X on an angle


    // // columns
    // for (int i = 0; i < gridWidth+1; i++) {
    //     DrawLine3D(
    //         {spacing * i, minHeight, 0},
    //         {spacing * i, minHeight + spacing * gridHeight, 0},
    //         WHITE);
    // }
    // // rows
    // for (int j = 0; j < gridHeight+1; j++) {
    //     DrawLine3D(
    //         {0, minHeight + spacing * j, 0},
    //         {gridWidth*spacing, minHeight + spacing * j, 0},
    //         WHITE);
    // }

    // DrawLine3D({}, {}, WHITE);


}

void LoadFontData() {
    std::ifstream file("drone_font_clean.csv");
    if (!file.is_open()) {
        file.open("../drone_font_clean.csv"); // Fallback for CLion debug folder
    }

    if (!file.is_open()) {
        TraceLog(LOG_ERROR, "CRITICAL ERROR: Could not find drone_font_clean.csv!");
        return; // Exit early
    }

    std::string line;



    // Skip the header line
    std::getline(file, line);

    while (std::getline(file, line)) {
        std::stringstream ss(line);
        std::string token;
        FontPixel pixel;

        int col = 0;
        while (std::getline(ss, token, ',')) {
            if (col == 1) {
                // Strip the quotes surrounding the character in the CSV
                std::string cleanChar = "";
                for (char ch : token) {
                    if (ch != '"') cleanChar += ch;
                }
                if (!cleanChar.empty()) pixel.character = cleanChar[0];
            }
            if (col == 5) pixel.rowIndex = std::stoi(token);
            if (col == 6) pixel.colIndex = std::stoi(token);
            if (col == 8) {
                // Using .find() makes this immune to hidden \r or space characters
                pixel.droneOn = (token.find("TRUE") != std::string::npos);
            }
            col++;
        }
        fontData.push_back(pixel);
    }
}

void AssignDroneTargets() {
    int activeDroneCount = 0;
    int currentColumnOffset = 0;
    int characterWidth = 4; // 3 columns per character + 1 column spacing

    // 1. Loop through typed characters
    for (char c : displayText) {

        // 2. Find matching pixels in the CSV data
        for (const auto& pixel : fontData) {
            if (pixel.character == c && pixel.droneOn) {

                if (activeDroneCount < totalDrones) {
                    // Calculate target based on DrawDisplay math
                    // 1. Calculate the raw row position as you did before
                    float invertedRow = gridHeight - pixel.rowIndex;

                    // 2. Adjust the length to center the drone vertically ALONG the angled plane
                    // We subtract half the spacing so it sits between the top and bottom grid lines
                    float centeredLength = (spacing * invertedRow) - (spacing / 2.0f);

                    // 3. X moves POSITIVELY to draw left-to-right.
                    // We add (spacing / 2.0f) at the start to center it horizontally inside the first cell.
                    float targetX = (spacing / 2.0f) + (spacing * (currentColumnOffset + pixel.colIndex));

                    // 4. Apply your display angle math using the centeredLength
                    float targetY = minHeight + (centeredLength * cos(angle));
                    float targetZ = centeredLength * sin(angle);
                    // Assign to drone
                    drones[activeDroneCount].targetPosition = {targetX, targetY, targetZ};
                    activeDroneCount++;
                }
            }
        }
        // Shift over for the next letter
        currentColumnOffset += characterWidth;
    }

    // 3. Send unused drones back to a neat grid on the ground
    for (int i = activeDroneCount; i < totalDrones; i++) {

        int unusedIndex = i - activeDroneCount;

        // Calculate a grid layout for the leftover drones
        int row = unusedIndex / totalDroneColumn;
        int col = unusedIndex % totalDroneColumn;

        float targetX = spacing/2 + col * spacing;
        float targetY = 0.0f; // Ground level
        float targetZ = spacing/2 + (row * spacing); // Place them safely behind the origin

        drones[i].targetPosition = { targetX, targetY, targetZ };
    }
}

