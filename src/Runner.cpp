#include "Runner.h"
#define RLIGHTS_IMPLEMENTATION
#include "rlgl.h"
#include "rlights.h"
#include "rlImGui.h"

Runner::Runner() : swarm(gridGroundSize, gridSpacing), timerLoc(),
                   lightPosition({35 * 1.5f / 2.0f, 100.0f, 35 * 1.5f / 2.0f}),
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

    rlImGuiSetup(true);

    starCube = GenMeshCube(1.0f, 1.0f, 1.0f);
    starSkybox = LoadModelFromMesh(starCube);
    starSkybox.materials[0].shader = LoadShader(
        "resources/shaders/glsl330/starfield.vs",
        "resources/shaders/glsl330/starfield.fs"
    );

    int glowWidth  = GetScreenWidth()  / 2;
    int glowHeight = GetScreenHeight() / 2;

    glowTarget = LoadRenderTexture(glowWidth, glowHeight);
    SetTextureFilter(glowTarget.texture, TEXTURE_FILTER_BILINEAR);

    sceneTarget = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    bloomShader = LoadShader(0, "resources/shaders/glsl330/bloom.fs");

    bloomSizeLoc = GetShaderLocation(bloomShader, "size");
    Vector2 screenSize = { (float)GetScreenWidth(), (float)GetScreenHeight() };
    SetShaderValue(bloomShader, bloomSizeLoc, &screenSize, SHADER_UNIFORM_VEC2);

    timerLoc = GetShaderLocation(starSkybox.materials[0].shader, "time");

    grassTexture = LoadTexture("resources/concrete.png");
    groundMesh = GenMeshPlane(gridGroundSize * gridSpacing , gridGroundSize * gridSpacing,planeMultiplier, planeMultiplier);
    groundModel = LoadModelFromMesh(groundMesh);
    groundModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = grassTexture;

    moonTexture = LoadTexture("resources/moon.png");
    moonMesh = GenMeshSphere(3, 32, 32);
    moonModel = LoadModelFromMesh(moonMesh);
    moonModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = moonTexture;

    shader = LoadShader("resources/shaders/glsl330/lighting_instancing.vs", "resources/shaders/glsl330/lighting.fs");
    shader.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(shader, "viewPos");
    shader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(shader, "mvp");
    shader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocationAttrib(shader, "instanceTransform");

    int ambientLoc = GetShaderLocation(shader, "ambient");
    SetShaderValue(shader, ambientLoc, (float[4]){ 0.2f, 0.2f, 0.2f, 1.0f }, SHADER_UNIFORM_VEC4);

    light = CreateLight(LIGHT_DIRECTIONAL, lightPosition, Vector3Zero(), WHITE, shader);

    int slices = 24; float droneRadius = 0.25f;
    swarm.InitializeGraphics(shader, gridSpacing, droneRadius, slices);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(20, 20);
}

void Runner::Update() {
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

    float elapsed = (float)GetTime();
    SetShaderValue(starSkybox.materials[0].shader, timerLoc, &elapsed, SHADER_UNIFORM_FLOAT);

    float dt = 10.0f * GetFrameTime();

    if (IsKeyPressed(KEY_TAB)) showInstructions = !showInstructions;
    if (IsKeyPressed(KEY_F1)) {
        toggleWrite = !toggleWrite;
        toggleCursor = !toggleCursor;
        if (toggleCursor) EnableCursor();
        else DisableCursor();
    }
    if (IsKeyPressed(KEY_F2)) swarm.ResetGround();
    if (IsKeyPressed(KEY_F3)) swarm.ResetDisplay();
    if (IsKeyPressed(KEY_F4)) swarm.RandomizeColor();
    if (IsKeyPressed(KEY_F5)) {
        swarm.ToggleSwarmActive();
    }
    if (IsKeyPressed(KEY_F6)) swarm.displayToggle = !swarm.displayToggle;
    if (IsKeyPressed(KEY_F11)) ToggleFullscreen();

    if (IsKeyPressed(KEY_PAGE_UP)) swarm.ScrollUp();
    if (IsKeyPressed(KEY_PAGE_DOWN)) swarm.ScrollDown();

    if (toggleWrite) {
        int key = GetCharPressed();
        while (key > 0) {
            if ((key >= 32) && (key <= 125)) swarm.ProcessTyping(key);
            key = GetCharPressed();
        }
        if (IsKeyPressed(KEY_BACKSPACE)) swarm.ProcessBackspace();
        if (IsKeyPressed(KEY_ENTER)) swarm.ProcessEnter();
    } else {
        UpdateCamera(&camera.GetCamera(), CAMERA_FREE);

        if (IsKeyDown(KEY_U)) lightPosition.y += dt;
        if (IsKeyDown(KEY_J)) lightPosition.y -= dt;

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

        if (IsKeyDown(KEY_PERIOD)) swarm.AdjustLightSpread(rt);
        if (IsKeyDown(KEY_COMMA))  swarm.AdjustLightSpread(-rt);

        if (IsKeyPressed(KEY_RIGHT_BRACKET)) swarm.AdjustDisplayWidth(5);
        if (IsKeyPressed(KEY_LEFT_BRACKET)) swarm.AdjustDisplayWidth(-5);
        if (IsKeyPressed(KEY_EQUAL)) swarm.AdjustDroneCount(1);
        if (IsKeyPressed(KEY_MINUS)) swarm.AdjustDroneCount(-1);
        if (IsKeyPressed(KEY_P)) swarm.AdjustDisplayLines(1);
        if (IsKeyPressed(KEY_O)) swarm.AdjustDisplayLines(-1);
    }

    swarm.AnimateDrones();
}

void Runner::Draw() {
    // ---- PASS 1: render ONLY drone
    BeginTextureMode(glowTarget);
    ClearBackground(BLACK);
    BeginMode3D(camera.GetCamera());
    DrawModel(moonModel, lightPosition, 1, GRAY);
    swarm.DrawDrones();
    EndMode3D();
    EndTextureMode();

    // ---- PASS 2: normal scene
    ClearBackground((Color){ 45, 45, 45, 255 });
    BeginMode3D(camera.GetCamera());
    DrawModel(groundModel, {}, 1, WHITE);
    DrawModel(moonModel, lightPosition, 1, WHITE);

    swarm.DrawDrones();

    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    DrawModel(starSkybox, (Vector3){0,0,0}, 500.0f, WHITE);
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    EndMode3D();

    // ---- PASS 3: composite blurred glow
    BeginBlendMode(BLEND_ADDITIVE);
    BeginShaderMode(bloomShader);
    DrawTexturePro(glowTarget.texture,
        (Rectangle){ 0, 0, (float)glowTarget.texture.width, -(float)glowTarget.texture.height },
        (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
        (Vector2){ 0, 0 }, 0.0f, WHITE);
    EndShaderMode();
    EndBlendMode();

    // ---- PASS 4: UI and HUD ----
    rlImGuiBegin();
        swarm.DrawDemonstrationUI();
    rlImGuiEnd();
}

void Runner::Shutdown() {
    UnloadShader(shader);
    UnloadShader(starSkybox.materials[0].shader);
    UnloadModel(starSkybox);
    UnloadRenderTexture(sceneTarget);
    UnloadShader(bloomShader);
    rlImGuiShutdown();
    CloseWindow();
}