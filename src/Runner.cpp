#include "Runner.h"
#define RLIGHTS_IMPLEMENTATION
#include "rlgl.h"
#include "rlights.h"

Runner::Runner() : swarm(gridGroundSize, gridSpacing), timerLoc(),
                   lightPosition({35 * 1.5f / 2.0f, 100.0f, 35 * 1.5f / 2.0f}), // gridSize * spacing / 2
                    toggleCursor(true), toggleWrite(true), boxSelected(false) {
};

void Runner::Run() {
    Initialize();
    while (!WindowShouldClose()) {
        Update();
        BeginDrawing();
        Draw();
        EndDrawing();
    }
    Shutdown();
}

void Runner::Initialize() {
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "SMS");
    SetTargetFPS(60);

    // skybox
    starCube = GenMeshCube(1.0f, 1.0f, 1.0f);
    starSkybox = LoadModelFromMesh(starCube);

    starSkybox.materials[0].shader = LoadShader(
    "resources/shaders/glsl330/starfield.vs",
    "resources/shaders/glsl330/starfield.fs"
    );

    // bloom/glow setup
    int glowWidth  = GetScreenWidth()  / 2;
    int glowHeight = GetScreenHeight() / 2;

    glowTarget = LoadRenderTexture(glowWidth, glowHeight);

    // Optional but recommended: smooth filtering so the low-res glow
    // doesn't look blocky when scaled back up to screen size
    SetTextureFilter(glowTarget.texture, TEXTURE_FILTER_BILINEAR);

    sceneTarget = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    bloomShader = LoadShader(0, "resources/shaders/glsl330/bloom.fs");

    bloomSizeLoc = GetShaderLocation(bloomShader, "size");
    Vector2 screenSize = { (float)GetScreenWidth(), (float)GetScreenHeight() };
    SetShaderValue(bloomShader, bloomSizeLoc, &screenSize, SHADER_UNIFORM_VEC2);


    timerLoc = GetShaderLocation(starSkybox.materials[0].shader, "time");

    // load image
    grassTexture = LoadTexture("resources/concrete.png");
    // create geometry; res x and res y is subdivision
    groundMesh = GenMeshPlane(gridGroundSize * gridSpacing , gridGroundSize * gridSpacing,planeMultiplier, planeMultiplier);
    // load geometry
    groundModel = LoadModelFromMesh(groundMesh);
    // add base color
    groundModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = grassTexture;

    // load image
    moonTexture = LoadTexture("resources/moon.png");
    // create geometry; res x and res y is subdivision
    moonMesh = GenMeshSphere(3, 32, 32);
    // load geometry
    moonModel = LoadModelFromMesh(moonMesh);
    // add base color
    moonModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = moonTexture;

    shader = LoadShader("resources/shaders/glsl330/lighting_instancing.vs", "resources/shaders/glsl330/lighting.fs");
    shader.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(shader, "viewPos");
    shader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(shader, "mvp");
    shader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocationAttrib(shader, "instanceTransform");

    int ambientLoc = GetShaderLocation(shader, "ambient");
    printf("ambientLoc = %d\n", ambientLoc);
    SetShaderValue(shader, ambientLoc, (float[4]){ 0.2f, 0.2f, 0.2f, 1.0f }, SHADER_UNIFORM_VEC4);

    light = CreateLight(LIGHT_DIRECTIONAL, lightPosition, Vector3Zero(), WHITE, shader);

    // Initialize Swarm logic completely encapsulated
    int slices = 24; float droneRadius = 0.25f;
    swarm.InitializeGraphics(shader, gridSpacing, droneRadius, slices);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.AssignDroneTargets();
}

void Runner::Update() {
    // bloom to update if window is resized
    if (IsWindowResized()) {
        UnloadRenderTexture(glowTarget);

        int glowWidth  = GetScreenWidth() ;
        int glowHeight = GetScreenHeight() ;
        glowTarget = LoadRenderTexture(glowWidth, glowHeight);
        SetTextureFilter(glowTarget.texture, TEXTURE_FILTER_BILINEAR);

        Vector2 glowSize = { (float)glowWidth, (float)glowHeight };
        SetShaderValue(bloomShader, bloomSizeLoc, &glowSize, SHADER_UNIFORM_VEC2);
    }

    camera.Update();
    float cameraPos[3] = { camera.GetCamera().position.x, camera.GetCamera().position.y, camera.GetCamera().position.z };
    SetShaderValue(shader, shader.locs[SHADER_LOC_VECTOR_VIEW], cameraPos, SHADER_UNIFORM_VEC3);

    light.position = lightPosition;
    UpdateLightValues(shader, light);

    // skybox
    float elapsed = (float)GetTime(); // raylib's running time in seconds
    SetShaderValue(starSkybox.materials[0].shader, timerLoc, &elapsed, SHADER_UNIFORM_FLOAT);

    // change value with dt * actual time
    float dt = 10.0f * GetFrameTime();

    if (IsKeyPressed(KEY_TAB)) showInstructions = !showInstructions;
    if (IsKeyPressed(KEY_F1)) {
        toggleWrite = !toggleWrite; // toggle write

        toggleCursor = !toggleCursor;   // cursor flag
        if (toggleCursor) EnableCursor();
        else DisableCursor();
    }
    if (IsKeyPressed(KEY_F2)) swarm.ResetGround();
    if (IsKeyPressed(KEY_F3)) swarm.ResetDisplay();
    if (IsKeyPressed(KEY_F4)) swarm.RandomizeColor();
    if (IsKeyPressed(KEY_F5)) {
        swarm.ToggleSwarmActive(); // Or however you flip the boolean
    }
    if (IsKeyPressed(KEY_F6)) swarm.displayToggle = !swarm.displayToggle;
    if (IsKeyPressed(KEY_F7)) swarm.ToggleScrollMode();
    if (IsKeyPressed(KEY_F11)) ToggleFullscreen();

    // picker, select drone optional
    // if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
    //     Ray ray = GetMouseRay(GetMousePosition(), camera.GetCamera());
    //     boxSelected = swarm.HandlePicking(ray);
    // }
    // Scrolling
    if (IsKeyPressed(KEY_PAGE_UP)) {
        swarm.ScrollUp();
    }
    if (IsKeyPressed(KEY_PAGE_DOWN)) {
        swarm.ScrollDown();
    }
    if (toggleWrite && swarm.isSwarmActive) {
        int key = GetCharPressed();
        while (key > 0) {
            if ((key >= 32) && (key <= 125)) swarm.ProcessTyping(key);
            key = GetCharPressed();
        }
        if (IsKeyPressed(KEY_BACKSPACE)) swarm.ProcessBackspace();
        if (IsKeyPressed(KEY_ENTER)) swarm.ProcessEnter();
    } else {
        UpdateCamera(&camera.GetCamera(), CAMERA_FREE); // let camera be free anytime; actually don't do that, interferes with keyboard keys

        if (IsKeyDown(KEY_U)) lightPosition.y += dt;
        if (IsKeyDown(KEY_J)) lightPosition.y -= dt;

        // Display Translations & Rotations passed down
        if (IsKeyDown(KEY_UP))    swarm.AddDisplayOffset({0, dt, 0});
        if (IsKeyDown(KEY_DOWN))  swarm.AddDisplayOffset({0, -dt, 0});
        if (IsKeyDown(KEY_RIGHT)) swarm.AddDisplayOffset({dt, 0, 0});
        if (IsKeyDown(KEY_LEFT))  swarm.AddDisplayOffset({-dt, 0, 0});
        if (IsKeyDown(KEY_Y))     swarm.AddDisplayOffset({0, 0, dt});
        if (IsKeyDown(KEY_H))     swarm.AddDisplayOffset({0, 0, -dt});

        float rt = 1.0f * GetFrameTime();
        if (IsKeyDown(KEY_R)) swarm.AddDisplayRotation({rt, 0, 0});
        if (IsKeyDown(KEY_F)) swarm.AddDisplayRotation({-rt, 0, 0});
        if (IsKeyDown(KEY_T)) swarm.AddDisplayRotation({0, rt, 0});
        if (IsKeyDown(KEY_G)) swarm.AddDisplayRotation({0, -rt, 0});

        // Grid/Drone adjustments
        if (IsKeyDown(KEY_PERIOD)) swarm.AdjustLightSpread(rt);
        if (IsKeyDown(KEY_COMMA))  swarm.AdjustLightSpread(-rt);


        // Adjusting Display Width
        if (IsKeyPressed(KEY_RIGHT_BRACKET)) {
            swarm.AdjustDisplayWidth(5); // Increase width by 5 "pixels"
        }
        if (IsKeyPressed(KEY_LEFT_BRACKET)) {
            swarm.AdjustDisplayWidth(-5); // Decrease width by 5 "pixels"
        }

        // Adjusting Display Lines (Optional, map to whatever keys you prefer)
        if (IsKeyPressed(KEY_EQUAL)) {
            swarm.AdjustDroneCount(1);  // Increases totalDroneRow by 1
        }
        if (IsKeyPressed(KEY_MINUS)) {
            swarm.AdjustDroneCount(-1); // Decreases totalDroneRow by 1
        }

        // Ground offset
        // if (IsKeyDown(KEY_Z)) swarm.AddGroundOffset({-dt, 0, 0});
        // if (IsKeyDown(KEY_X)) swarm.AddGroundOffset({dt, 0, 0});
        // if (IsKeyDown(KEY_C)) swarm.AddGroundOffset({0, 0, -dt});
        // if (IsKeyDown(KEY_V)) swarm.AddGroundOffset({0, 0, dt});

        if (IsKeyPressed(KEY_P)) {
            swarm.AdjustDisplayLines(1); // Increase max lines
        }
        if (IsKeyPressed(KEY_O)) {
            swarm.AdjustDisplayLines(-1); // Decrease max lines
        }
    }

    swarm.AnimateDrones();
}

void Runner::Draw() {
    // ---- PASS 1: render ONLY drone
    BeginTextureMode(glowTarget);
        ClearBackground(BLACK);
        BeginMode3D(camera.GetCamera());
            DrawModel(moonModel, lightPosition, 1, WHITE);
            swarm.DrawDrones();
        EndMode3D();
    EndTextureMode();

    // ---- PASS 2: normal scene, drawn directly to the screen ----
    ClearBackground(DARKGRAY);
    BeginMode3D(camera.GetCamera());
    DrawModel(groundModel, {}, 1, WHITE);
    DrawModel(moonModel, lightPosition, 1, WHITE);
    swarm.DrawDisplayGrid();
    swarm.DrawDrones();

    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    DrawModel(starSkybox, (Vector3){0,0,0}, 500.0f, WHITE);
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    EndMode3D();

    // ---- PASS 3: composite blurred glow on top, additively, in 2D ----
    BeginBlendMode(BLEND_ADDITIVE);
    BeginShaderMode(bloomShader);
    DrawTexturePro(glowTarget.texture,
        (Rectangle){ 0, 0, (float)glowTarget.texture.width, -(float)glowTarget.texture.height },
        (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
        (Vector2){ 0, 0 }, 0.0f, WHITE);
    EndShaderMode();
    EndBlendMode();

    HUD();
}

void Runner::HUD()
{
    const int x = 10;
    int y = 10;
    const int line = FONT_NORMAL + 5;
    Color FONT_COLOR = WHITE;

    DrawText(TextFormat("FPS: %i", GetFPS()), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText("SMS Builder", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    // Only draw the long list if the toggle is true
    DrawText("TAB - Toggle Instructions", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    if (showInstructions) {
        DrawText("F1 - Toggle Write", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F2 - Reset Ground ", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F3 - Reset Display Grid", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F4 - Change Drone Color", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F5 - Toggle Lift/Land Drones", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F6 - Toggle Display Grid", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F7 - Toggle Scroll Mode (type + Enter sets ticker text)", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F11 - Toggle Fullscreen", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("R / F - Rotate Display (X Axis) tilt up/down", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("T / G - Rotate Display (Y Axis) tilt left/right", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("Y / H - Move Display (X Axis) forward/backward", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        // DrawText("Z X C V - Move Ground", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("U / J - Move Moon", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("O / P - Decrease / Increase Display Lines", x, y, FONT_NORMAL, GREEN); y += line; // Added new bind
        DrawText("[ / ] - Decrease / Increase Display Width", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("- / = - Decrease / Increase Drone Count", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText(". / , - Decrease / Increase Light Spread", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("Page Up / Down - Scroll Chat History", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    }
    // Swarm Data
    DrawText(TextFormat("Drone Count : %d", swarm.GetTotalDrones()), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Grid        : %d Rows x %d Columns", swarm.GetGridRows(), swarm.GetGridCols()), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Canvas Limit: %d Lines | %d Max Width", swarm.GetDisplayMaxLines(), swarm.GetDisplayMaxWidth()), x, y, FONT_NORMAL, GREEN); y += line;

    // Scrolling ticker status
    if (swarm.IsScrollModeActive()) {
        DrawText(TextFormat("Scroll Mode : ON  (%d slots)", swarm.GetScrollSlotCount()), x, y, FONT_NORMAL, GREEN); y += line;
    } else {
        DrawText("Scroll Mode : OFF (F7 to toggle)", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    }

    // Proximity safety check (Skybrush-style real-time proximity warning)
    if (swarm.GetMinPairwiseDistance() < 0.0f) {
        DrawText("Proximity   : n/a (swarm grounded)", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    } else if (swarm.HasProximityViolations()) {
        DrawText(TextFormat("Proximity   : %d VIOLATION(S)! closest %.2fm", swarm.GetProximityViolationCount(), swarm.GetMinPairwiseDistance()),
            x, y, FONT_NORMAL, RED); y += line;
    } else {
        DrawText(TextFormat("Proximity   : OK, closest %.2fm", swarm.GetMinPairwiseDistance()), x, y, FONT_NORMAL, GREEN); y += line;
    }

    // Camera Data
    DrawText(TextFormat("Camera Position : X %.2f  Y %.2f  Z %.2f", camera.GetCamera().position.x, camera.GetCamera().position.y, camera.GetCamera().position.z),
        x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Camera Target   : X %.2f  Y %.2f  Z %.2f", camera.GetCamera().target.x, camera.GetCamera().target.y, camera.GetCamera().target.z),
        x, y, FONT_NORMAL, FONT_COLOR); y += line;

    // Swarm Positional Data (Properly linked to Swarm, not Camera)
    Vector3 dispPos = swarm.GetDisplayOffset();
    Vector3 dispRot = swarm.GetDisplayRotation();

    DrawText(TextFormat("Display Grid Position  : X %.2f  Y %.2f  Z %.2f", dispPos.x, dispPos.y, dispPos.z),
        x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Display Grid Angle  : X %.2f  Y %.2f  Z %.2f", dispRot.x, dispRot.y, dispRot.z),
        x, y, FONT_NORMAL, FONT_COLOR); y += line;

    // Centered Screen UI

    const char* flagText = TextFormat("Mode : %s", swarm.isSwarmActive ? "" : "Warning: No writing before liftoff (F5)");
    if (toggleWrite && !swarm.isSwarmActive) {
        DrawText(flagText, (GetScreenWidth() - MeasureText(flagText, FONT_NORMAL)) / 2,
    (int)(GetScreenHeight() * 0.5f + FONT_NORMAL + FONT_NORMAL), FONT_NORMAL, RED);
    }

    const char* modeText = TextFormat("Mode : %s", toggleWrite && swarm.isSwarmActive ? "Write" : "No Write");
    DrawText(modeText, (GetScreenWidth() - MeasureText(modeText, FONT_NORMAL)) / 2,
        (int)(GetScreenHeight() * 0.5f + FONT_NORMAL), FONT_NORMAL, GREEN);

    const char* displayTextStr = TextFormat("Display : %s", swarm.GetDisplayText().c_str());
    DrawText(displayTextStr, (GetScreenWidth() - MeasureText(displayTextStr, FONT_NORMAL)) / 2,
        (int)(GetScreenHeight() * 0.5f), FONT_NORMAL, GREEN);

    // if (boxSelected) {
    //     DrawText("BOX SELECTED", (WINDOW_WIDTH - MeasureText("BOX SELECTED", FONT_NORMAL)) / 2,
    //         (int)(WINDOW_HEIGHT * 0.1f), FONT_NORMAL, GREEN);
    // }
}

void Runner::Shutdown() {
    UnloadShader(shader);
    UnloadShader(starSkybox.materials[0].shader);
    UnloadModel(starSkybox);
    UnloadRenderTexture(sceneTarget);
    UnloadShader(bloomShader);
    CloseWindow();
}