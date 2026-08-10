#include "Runner.h"
#include "MessageTickerImGui.h"
#define RLIGHTS_IMPLEMENTATION
#include "rlgl.h"
#include "rlights.h"
#include "rlImGui.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

const message_ticker::UserProfile* FindUser(
    const std::vector<message_ticker::UserProfile>& users,
    const message_ticker::UserId id) {
    const auto user = std::find_if(users.begin(), users.end(), [id](const auto& candidate) {
        return candidate.id == id;
    });
    return user == users.end() ? nullptr : &*user;
}

bool ContainsUserId(const std::vector<message_ticker::UserId>& ids, const message_ticker::UserId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

void SetSpecificUserSelected(
    std::vector<message_ticker::UserId>& ids,
    const message_ticker::UserId id,
    const bool selected) {
    const auto existing = std::find(ids.begin(), ids.end(), id);
    if (selected && existing == ids.end()) {
        ids.push_back(id);
    } else if (!selected && existing != ids.end()) {
        ids.erase(existing);
    }
}

std::int64_t CurrentUnixMilliseconds() {
    return static_cast<std::int64_t>(GetTime() * 1000.0);
}

// The existing drone font/input pipeline is ASCII-only. Keep the ImGui
// composer in that same character domain so one reel cell really is one
// rendered character and the 3D display/ticker cannot split UTF-8 bytes.
int FilterTickerCharacter(ImGuiInputTextCallbackData* data) {
    return data->EventChar < 32 || data->EventChar > 125;
}

} // namespace

Runner::Runner() : swarm(gridGroundSize, gridSpacing), timerLoc(),
                   lightPosition({35 * 1.5f / 2.0f, 100.0f, 35 * 1.5f / 2.0f}), // gridSize * spacing / 2
                    boxSelected(false) {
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

    // The project already links rlImGui. Use its custom init path so the
    // ticker receives an explicit known-monospace font instead of whatever
    // happens to be the active UI font.
    rlImGuiBeginInitImGui();
    ImGui::StyleColorsDark();
    ImFontConfig tickerFontConfig;
    tickerFontConfig.SizePixels = tickerFontSize;
    tickerFontConfig.PixelSnapH = true;
#if IMGUI_VERSION_NUM >= 19200
    tickerFont = ImGui::GetIO().Fonts->AddFontDefaultBitmap(&tickerFontConfig);
#else
    tickerFont = ImGui::GetIO().Fonts->AddFontDefault(&tickerFontConfig);
#endif
    rlImGuiEndInitImGui();

    if (!message_ticker::IsAsciiMonospace(tickerFont, tickerFontSize)) {
        TraceLog(LOG_WARNING, "Message ticker font is not monospace; fixed-width reel layout is disabled");
    }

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
    // This project previously had no user model. These profiles use its
    // existing HUD colors and are the only user presentation source for the
    // ticker and message log.
    swarm.UpsertUser({1, "Operator", {WHITE.r, WHITE.g, WHITE.b, WHITE.a}});
    swarm.UpsertUser({2, "Flight", {GREEN.r, GREEN.g, GREEN.b, GREEN.a}});
    swarm.UpsertUser({3, "Safety", {RED.r, RED.g, RED.b, RED.a}});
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

    // Do not drain GetCharPressed() here: rlImGui owns text input for the
    // composer. The last frame's capture flags keep scene hotkeys/camera from
    // reacting while a text widget is active.
    const ImGuiIO& io = ImGui::GetIO();
    const bool keyboardCaptured = io.WantCaptureKeyboard;
    const bool mouseCaptured = io.WantCaptureMouse;
    const float dt = 10.0f * GetFrameTime();

    if (!keyboardCaptured) {
        if (IsKeyPressed(KEY_TAB)) showInstructions = !showInstructions;
        if (IsKeyPressed(KEY_F2)) swarm.ResetGround();
        if (IsKeyPressed(KEY_F3)) swarm.ResetDisplay();
        if (IsKeyPressed(KEY_F4)) swarm.RandomizeColor();
        if (IsKeyPressed(KEY_F5)) swarm.ToggleSwarmActive();
        if (IsKeyPressed(KEY_F6)) swarm.displayToggle = !swarm.displayToggle;
        if (IsKeyPressed(KEY_F11)) ToggleFullscreen();
        if (IsKeyPressed(KEY_PAGE_UP)) swarm.ScrollUp();
        if (IsKeyPressed(KEY_PAGE_DOWN)) swarm.ScrollDown();

        if (IsKeyDown(KEY_U)) lightPosition.y += dt;
        if (IsKeyDown(KEY_J)) lightPosition.y -= dt;

        if (IsKeyDown(KEY_UP))    swarm.AddDisplayOffset({0, dt, 0});
        if (IsKeyDown(KEY_DOWN))  swarm.AddDisplayOffset({0, -dt, 0});
        if (IsKeyDown(KEY_RIGHT)) swarm.AddDisplayOffset({dt, 0, 0});
        if (IsKeyDown(KEY_LEFT))  swarm.AddDisplayOffset({-dt, 0, 0});
        if (IsKeyDown(KEY_Y))     swarm.AddDisplayOffset({0, 0, dt});
        if (IsKeyDown(KEY_H))     swarm.AddDisplayOffset({0, 0, -dt});

        const float rotationStep = GetFrameTime();
        if (IsKeyDown(KEY_R)) swarm.AddDisplayRotation({rotationStep, 0, 0});
        if (IsKeyDown(KEY_F)) swarm.AddDisplayRotation({-rotationStep, 0, 0});
        if (IsKeyDown(KEY_T)) swarm.AddDisplayRotation({0, rotationStep, 0});
        if (IsKeyDown(KEY_G)) swarm.AddDisplayRotation({0, -rotationStep, 0});
        if (IsKeyDown(KEY_PERIOD)) swarm.AdjustLightSpread(rotationStep);
        if (IsKeyDown(KEY_COMMA))  swarm.AdjustLightSpread(-rotationStep);

        if (IsKeyPressed(KEY_RIGHT_BRACKET)) swarm.AdjustDisplayWidth(5);
        if (IsKeyPressed(KEY_LEFT_BRACKET)) swarm.AdjustDisplayWidth(-5);
        if (IsKeyPressed(KEY_EQUAL)) swarm.AdjustDroneCount(1);
        if (IsKeyPressed(KEY_MINUS)) swarm.AdjustDroneCount(-1);
        if (IsKeyPressed(KEY_P)) swarm.AdjustDisplayLines(1);
        if (IsKeyPressed(KEY_O)) swarm.AdjustDisplayLines(-1);
    }

    if (!keyboardCaptured && !mouseCaptured) {
        UpdateCamera(&camera.GetCamera(), CAMERA_FREE);
    }

    message_ticker::AdvanceTicker(tickerState, GetFrameTime(), tickerMotion);

    swarm.AnimateDrones();
}

void Runner::DrawMessageTickerPanel() {
    ImGui::SetNextWindowPos(
        ImVec2(std::max(10.0f, static_cast<float>(GetScreenWidth()) - 450.0f), 20.0f),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(430.0f, 0.0f), ImGuiCond_FirstUseEver);

    if (!ImGui::Begin("Message ticker")) {
        ImGui::End();
        return;
    }

    const auto& users = swarm.GetUsers();
    if (FindUser(users, activeUserId) == nullptr && !users.empty()) {
        activeUserId = users.front().id;
    }

    ImGui::TextUnformatted("Message source");
    if (ImGui::RadioButton("Recent messages", tickerBuildConfig.selection.mode == message_ticker::TickerMode::Global)) {
        tickerBuildConfig.selection.mode = message_ticker::TickerMode::Global;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Recent per user", tickerBuildConfig.selection.mode == message_ticker::TickerMode::PerUser)) {
        tickerBuildConfig.selection.mode = message_ticker::TickerMode::PerUser;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Specific users", tickerBuildConfig.selection.mode == message_ticker::TickerMode::SpecificUsers)) {
        tickerBuildConfig.selection.mode = message_ticker::TickerMode::SpecificUsers;
    }

    if (tickerBuildConfig.selection.mode == message_ticker::TickerMode::PerUser) {
        int perUserCount = static_cast<int>(tickerBuildConfig.selection.perUserCount);
        if (ImGui::SliderInt("Messages per user", &perUserCount, 1, 5)) {
            tickerBuildConfig.selection.perUserCount = static_cast<std::size_t>(perUserCount);
        }
    } else {
        int globalCount = static_cast<int>(tickerBuildConfig.selection.globalCount);
        if (ImGui::SliderInt("Most recent messages", &globalCount, 1, 12)) {
            tickerBuildConfig.selection.globalCount = static_cast<std::size_t>(globalCount);
        }
    }

    if (tickerBuildConfig.selection.mode == message_ticker::TickerMode::SpecificUsers) {
        ImGui::TextDisabled("Include users");
        for (const auto& user : users) {
            ImGui::PushID(static_cast<int>(user.id));
            bool selected = ContainsUserId(tickerBuildConfig.selection.specificUserIds, user.id);
            ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
            if (ImGui::Checkbox(user.displayName.c_str(), &selected)) {
                SetSpecificUserSelected(tickerBuildConfig.selection.specificUserIds, user.id, selected);
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Motion");
    int charsPerTick = static_cast<int>(tickerMotion.charactersPerTick);
    if (ImGui::SliderInt("Characters per tick", &charsPerTick, 1, 6)) {
        tickerMotion.charactersPerTick = static_cast<std::size_t>(charsPerTick);
    }
    int tickMilliseconds = static_cast<int>(tickerMotion.tickIntervalSeconds * 1000.0);
    if (ImGui::SliderInt("Tick interval (ms)", &tickMilliseconds, 40, 320)) {
        tickerMotion.tickIntervalSeconds = static_cast<double>(tickMilliseconds) / 1000.0;
    }
    int gapCharacters = static_cast<int>(tickerBuildConfig.gapCharacters);
    if (ImGui::SliderInt("Message gap", &gapCharacters, 1, 24)) {
        tickerBuildConfig.gapCharacters = static_cast<std::size_t>(gapCharacters);
    }
    if (ImGui::SliderInt("Ticker lines", &tickerLineCount, 1, 5)) {
        tickerBuildConfig.geometry.lineCount = static_cast<std::size_t>(tickerLineCount);
    }
    ImGui::Checkbox("Pause ticker", &tickerMotion.paused);

    ImGui::Separator();
    ImGui::TextUnformatted("Compose");
    const message_ticker::UserProfile* activeUser = FindUser(users, activeUserId);
    const char* activeUserName = activeUser != nullptr ? activeUser->displayName.c_str() : "Unknown";
    if (ImGui::BeginCombo("Author", activeUserName)) {
        for (const auto& user : users) {
            const bool isCurrent = user.id == activeUserId;
            ImGui::PushID(static_cast<int>(user.id));
            ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
            if (ImGui::Selectable(user.displayName.c_str(), isCurrent)) {
                activeUserId = user.id;
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
            if (isCurrent) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::PushItemWidth(-72.0f);
    const bool submitted = ImGui::InputText(
        "##compose-message",
        &composeBuffer,
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCharFilter,
        FilterTickerCharacter);
    const bool draftChanged = ImGui::IsItemEdited();
    ImGui::PopItemWidth();
    ImGui::SameLine();
    const bool sendClicked = ImGui::Button("Send");

    if (draftChanged) {
        swarm.SetLiveDraft(composeBuffer);
        message_ticker::NoteTyping(tickerState, activeUserId, GetTime());
    }
    if (submitted || sendClicked) {
        if (swarm.AppendMessage(activeUserId, composeBuffer, CurrentUnixMilliseconds()) != 0) {
            composeBuffer.clear();
            swarm.SetLiveDraft("");
            message_ticker::ClearTypingFor(tickerState, activeUserId);
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Message history");
    if (ImGui::SmallButton("All users")) {
        historyFilterUserId.reset();
    }
    for (const auto& user : users) {
        ImGui::SameLine();
        ImGui::PushID(static_cast<int>(user.id));
        ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
        if (ImGui::SmallButton(user.displayName.c_str())) {
            historyFilterUserId = user.id;
        }
        ImGui::PopStyleColor();
        ImGui::PopID();
    }

    message_ticker::MessageId deleteRequested = 0;
    if (ImGui::BeginChild(
            "MessageHistory",
            ImVec2(0.0f, 130.0f),
            ImGuiChildFlags_Borders,
            ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
        for (auto message = swarm.GetMessages().rbegin(); message != swarm.GetMessages().rend(); ++message) {
            if (historyFilterUserId.has_value() && message->authorId != historyFilterUserId.value()) {
                continue;
            }
            const message_ticker::UserProfile* user = FindUser(users, message->authorId);
            const char* name = user != nullptr ? user->displayName.c_str() : "Unknown";
            const ImVec4 color = user != nullptr
                                     ? message_ticker::ToImGuiColor(user->color)
                                     : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);

            ImGui::PushID(static_cast<int>(message->id));
            ImGui::TextColored(color, "%s:", name);
            ImGui::SameLine();
            ImGui::TextWrapped("%s", message->text.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Delete")) {
                deleteRequested = message->id;
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    } else {
        ImGui::EndChild();
    }
    if (deleteRequested != 0) {
        swarm.DeleteMessage(deleteRequested);
    }

    ImGui::Separator();
    if (tickerFont != nullptr) {
        tickerBuildConfig.geometry.lineCount = static_cast<std::size_t>(std::max(1, tickerLineCount));
        const message_ticker::ImGuiTickerLayout layout = message_ticker::MeasureMessageTicker(
            tickerFont,
            tickerFontSize,
            tickerBuildConfig.geometry.lineCount);
        tickerBuildConfig.geometry = layout.geometry;

        message_ticker::EnsureTickerReel(
            tickerState,
            swarm.GetMessages(),
            swarm.GetUsers(),
            swarm.GetMessageRevision(),
            swarm.GetUserPresentationRevision(),
            tickerBuildConfig);
        ImGui::TextDisabled(
            "Ticker: %zu characters per line, %zu lines",
            layout.geometry.charsPerLine,
            layout.geometry.lineCount);
        message_ticker::DrawMessageTickerReel(tickerState, layout);
    } else {
        ImGui::TextDisabled("Ticker font could not be loaded.");
    }

    if (const auto typingUser = message_ticker::CurrentTypingUser(
            tickerState, GetTime(), kTypingHoldSeconds);
        typingUser.has_value()) {
        const message_ticker::UserProfile* user = FindUser(users, typingUser.value());
        if (user != nullptr) {
            ImGui::TextColored(message_ticker::ToImGuiColor(user->color), "%s", user->displayName.c_str());
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::TextDisabled(" is typing...");
        } else {
            ImGui::TextDisabled("Someone is typing...");
        }
    }

    ImGui::End();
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

    // ImGui is composited last so the ticker panel shares the app's ordinary
    // dark UI styling without changing the 3D scene rendering above.
    rlImGuiBegin();
    DrawMessageTickerPanel();
    rlImGuiEnd();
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
        DrawText("Message ticker panel - Compose messages", x, y, FONT_NORMAL, GREEN); y += line;
        DrawText("F2 - Reset Ground ", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F3 - Reset Display Grid", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F4 - Change Drone Color", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F5 - Toggle Lift/Land Drones", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F6 - Toggle Display Grid", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("F7 - Toggle Instructions", x, y, FONT_NORMAL, FONT_COLOR); y += line;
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

    const char* flagText = TextFormat("Mode : %s", swarm.isSwarmActive ? "" : "Warning: drones are grounded (F5)");
    if (!swarm.isSwarmActive) {
        DrawText(flagText, (GetScreenWidth() - MeasureText(flagText, FONT_NORMAL)) / 2,
    (int)(GetScreenHeight() * 0.5f + FONT_NORMAL + FONT_NORMAL), FONT_NORMAL, RED);
    }

    const char* modeText = "Composer : Message ticker panel";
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
    rlImGuiShutdown();
    UnloadShader(shader);
    UnloadShader(starSkybox.materials[0].shader);
    UnloadModel(starSkybox);
    UnloadRenderTexture(sceneTarget);
    UnloadShader(bloomShader);
    CloseWindow();
}
