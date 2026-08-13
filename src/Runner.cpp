#include "Runner.h"
#include "MessageTickerImGui.h"
#define RLIGHTS_IMPLEMENTATION
#include "rlgl.h"
#include "rlights.h"
#include "rlImGui.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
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

message_ticker::Rgba8 ToRgba8(const float color[4]) {
    const auto channel = [](const float value) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    return {channel(color[0]), channel(color[1]), channel(color[2]), channel(color[3])};
}

bool IsActiveUser(const message_ticker::UserProfile* user) {
    return user != nullptr && user->active;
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

constexpr float kReferenceUiWidth = 1920.0f;
constexpr float kReferenceUiHeight = 1080.0f;
constexpr float kMaximumUiScale = 2.5f;

float ResolutionUiScale(const int width, const int height) {
    if (width <= 0 || height <= 0) {
        return 1.0f;
    }
    return std::max(
        1.0f,
        std::min(
            static_cast<float>(width) / kReferenceUiWidth,
            static_cast<float>(height) / kReferenceUiHeight));
}

float DpiUiScale() {
    const Vector2 dpi = GetWindowScaleDPI();
    return std::max({1.0f, dpi.x, dpi.y});
}

float ClampUiScale(const float scale) {
    return std::clamp(scale, 1.0f, kMaximumUiScale);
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

float Runner::GetDesiredImGuiScale() const {
    int width = GetScreenWidth();
    int height = GetScreenHeight();
    if (IsWindowFullscreen()) {
        const int monitor = GetCurrentMonitor();
        width = GetMonitorWidth(monitor);
        height = GetMonitorHeight(monitor);
    }
    return ClampUiScale(std::max(DpiUiScale(), ResolutionUiScale(width, height)));
}

float Runner::GetMaximumImGuiScale() const {
    const int monitor = GetCurrentMonitor();
    return ClampUiScale(std::max(
        GetDesiredImGuiScale(),
        std::max(
            DpiUiScale(),
            ResolutionUiScale(GetMonitorWidth(monitor), GetMonitorHeight(monitor)))));
}

void Runner::RefreshImGuiScale() {
    const float desiredScale = GetDesiredImGuiScale();
    if (std::fabs(desiredScale - imguiScale) < 0.001f) {
        return;
    }

    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(desiredScale / imguiScale);
#if IMGUI_VERSION_NUM >= 19200
    style.FontScaleMain = desiredScale / imguiFontAtlasScale;
#else
    ImGui::GetIO().FontGlobalScale = desiredScale / imguiFontAtlasScale;
#endif
    imguiScale = desiredScale;
    tickerFontSize = kBaseTickerFontSize * imguiScale;
}

void Runner::RefreshTypingPresence() {
    const bool wasTyping = currentTypingPresence.has_value();
    currentTypingPresence = message_ticker::CurrentTypingPresence(
        tickerState.typingPresence,
        GetTime(),
        typingIdleSeconds,
        kTypingDwellSeconds);
    if (currentTypingPresence.has_value()) {
        swarm.SetLiveDraft(
            currentTypingPresence->userId,
            currentTypingPresence->draft);
    } else if (wasTyping) {
        // Silence is a handoff, not a clear.  The already-visible text stays
        // where it is, then circulates left through the physical queue.
        swarm.BeginDisplayLoop();
    }
}

void Runner::ApplySharedTickerGeometry() {
    tickerLineCount = std::clamp(tickerLineCount, 1, 10);
    // Width is not an operator knob in the queue model: divide the fleet
    // across the requested number of lines using the CSV-derived planning
    // cost of roughly three drones per seven-high display column.
    autoFitTickerWidth = true;
    tickerViewportColumns = std::clamp(
        std::max(1, swarm.GetOptimalDisplayWidthForLines(tickerLineCount)),
        1,
        180);

    // The ticker cache supplies a flat message source only.  Its legacy
    // character-cell geometry is deliberately kept minimal; the physical
    // drone viewport is governed exclusively by native CSV columns above.
    tickerBuildConfig.geometry = {
        1,
        1,
    };
    // Author identity stays in the local history; the airborne display uses
    // all of its physical columns for the message itself.
    showTickerUserNames = false;
    tickerBuildConfig.showAuthorNames = false;
    swarm.SetTickerShowUserNames(false);
    swarm.SetTickerGeometry(tickerViewportColumns, tickerLineCount);
    tickerBuildConfig.minimumVisibleCellCount = swarm.GetTickerViewportCharacterCapacity();
}

void Runner::Initialize() {
    // Keep raylib in its native-resolution framebuffer and scale the ImGui
    // geometry/fonts explicitly. FLAG_WINDOW_HIGHDPI would upscale a lower
    // resolution framebuffer and makes text blurrier on 4K displays.
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "SMS");
    SetTargetFPS(60);

    imguiScale = GetDesiredImGuiScale();
    // Bake enough font detail for the current monitor's full native size, so
    // F11/resize scaling stays crisp instead of merely enlarging 13px glyphs.
    imguiFontAtlasScale = GetMaximumImGuiScale();
    tickerFontSize = kBaseTickerFontSize * imguiScale;

    // The project already links rlImGui. Use its custom init path so the
    // ticker receives an explicit known-monospace font instead of whatever
    // happens to be the active UI font.
    rlImGuiBeginInitImGui();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.Fonts->Clear();
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(imguiScale);
#if IMGUI_VERSION_NUM >= 19200
    style.FontScaleMain = imguiScale / imguiFontAtlasScale;
#else
    io.FontGlobalScale = imguiScale / imguiFontAtlasScale;
#endif

    ImFontConfig uiFontConfig;
    uiFontConfig.SizePixels = kBaseImGuiFontSize * imguiFontAtlasScale;
    uiFontConfig.PixelSnapH = true;
#if IMGUI_VERSION_NUM >= 19200
    uiFontConfig.RasterizerDensity = imguiFontAtlasScale;
#else
    uiFontConfig.RasterizerMultiply = imguiFontAtlasScale;
#endif
    io.Fonts->AddFontDefault(&uiFontConfig);

    ImFontConfig tickerFontConfig;
    tickerFontConfig.SizePixels = kBaseTickerFontSize * imguiFontAtlasScale;
    tickerFontConfig.PixelSnapH = true;
#if IMGUI_VERSION_NUM >= 19200
    tickerFontConfig.RasterizerDensity = imguiFontAtlasScale;
#else
    tickerFontConfig.RasterizerMultiply = imguiFontAtlasScale;
#endif
#if IMGUI_VERSION_NUM >= 19200
    tickerFont = io.Fonts->AddFontDefaultBitmap(&tickerFontConfig);
#else
    tickerFont = io.Fonts->AddFontDefault(&tickerFontConfig);
#endif
    rlImGuiEndInitImGui();

    // Start in camera mode. rlImGui is configured not to override this; F1 is
    // the only place that changes cursor ownership.
    DisableCursor();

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
    // The physical-column queue drives the airborne display and F6 grid.
    // Auto-fit uses the CSV-derived three-drone planning average and the
    // default fleet size before the first ticker source is bound.
    ApplySharedTickerGeometry();
    // This project previously had no user model. These profiles use its
    // existing HUD colors and are the only user presentation source for the
    // ticker and message log.
    swarm.UpsertUser({1, "Operator", {WHITE.r, WHITE.g, WHITE.b, WHITE.a}});
    swarm.UpsertUser({2, "Flight", {GREEN.r, GREEN.g, GREEN.b, GREEN.a}});
    swarm.UpsertUser({3, "Safety", {RED.r, RED.g, RED.b, RED.a}});
    swarm.AssignDroneTargets();
}

void Runner::Update() {
    // F1 deliberately bypasses ImGui's capture flags. It is the explicit mode
    // switch the user can always use to leave a focused text field and return
    // to camera controls.
    if (IsKeyPressed(KEY_F1)) {
        writeMode = !writeMode;
        if (writeMode) {
            EnableCursor();
        } else {
            ImGui::SetWindowFocus(nullptr);
            DisableCursor();
        }
    }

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
    RefreshImGuiScale();

    camera.Update();
    float cameraPos[3] = { camera.GetCamera().position.x, camera.GetCamera().position.y, camera.GetCamera().position.z };
    SetShaderValue(shader, shader.locs[SHADER_LOC_VECTOR_VIEW], cameraPos, SHADER_UNIFORM_VEC3);

    light.position = lightPosition;
    UpdateLightValues(shader, light);

    // skybox
    float elapsed = (float)GetTime(); // raylib's running time in seconds
    SetShaderValue(starSkybox.materials[0].shader, timerLoc, &elapsed, SHADER_UNIFORM_FLOAT);

    // Do not drain GetCharPressed() here: rlImGui owns text input for the
    // composer. F1 only controls cursor/camera ownership; global command keys
    // remain usable in both modes.
    const float dt = 10.0f * GetFrameTime();

    if (IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_F7)) showInstructions = !showInstructions;
    if (IsKeyPressed(KEY_F2)) swarm.ResetGround();
    if (IsKeyPressed(KEY_F3)) swarm.ResetDisplay();
    if (IsKeyPressed(KEY_F4)) swarm.RandomizeColor();
    if (IsKeyPressed(KEY_F5)) swarm.ToggleSwarmActive();
    if (IsKeyPressed(KEY_F6)) swarm.SetDisplayGridVisible(!swarm.IsDisplayGridVisible());
    if (IsKeyPressed(KEY_F11)) ToggleFullscreen();

    if (!writeMode) {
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

        if (IsKeyPressed(KEY_EQUAL)) swarm.AdjustDroneCount(1);
        if (IsKeyPressed(KEY_MINUS)) swarm.AdjustDroneCount(-1);
        if (IsKeyPressed(KEY_P)) ++tickerLineCount;
        if (IsKeyPressed(KEY_O)) tickerLineCount = std::max(1, tickerLineCount - 1);
    }

    if (!writeMode) {
        UpdateCamera(&camera.GetCamera(), CAMERA_FREE);
    }

    RefreshTypingPresence();

    // Rebuilding compares a plain key and is cheap on ordinary frames. The
    // physical display and ImGui ticker receive the same logical geometry.
    ApplySharedTickerGeometry();
    const bool tickerRebuilt = message_ticker::EnsureTickerReel(
        tickerState,
        swarm.GetMessages(),
        swarm.GetUsers(),
        swarm.GetMessageRevision(),
        swarm.GetUserPresentationRevision(),
        tickerBuildConfig);
    if (tickerRebuilt) {
        if (swarm.SetTickerReelView(tickerState)) {
            tickerState.tickAccumulatorSeconds = 0.0;
        }
    } else if ((swarm.IsDisplayLooping() || swarm.HasPendingTypingColumns()) &&
               !tickerMotion.paused && tickerMotion.tickIntervalSeconds > 0.0) {
        // This is deliberately cadence-driven, not formation-completion-driven:
        // a new column can enter the right edge while the outgoing left column
        // is still flying back to the queue.  A tick moves native physical CSV
        // columns, not whole character stations, from right to left.
        tickerState.tickAccumulatorSeconds += std::min(
            static_cast<double>(GetFrameTime()),
            tickerMotion.tickIntervalSeconds);
        if (tickerState.tickAccumulatorSeconds >= tickerMotion.tickIntervalSeconds) {
            tickerState.tickAccumulatorSeconds = 0.0;
            const std::size_t columns = std::max<std::size_t>(1, tickerMotion.charactersPerTick);
            if (swarm.IsDisplayLooping()) {
                swarm.AdvanceDisplayLoop(columns);
            } else {
                swarm.AdvanceTypingDisplay(columns);
            }
        }
    } else {
        // A paused display or a draft with no newly typed columns does not
        // accrue hidden scroll time that would skip a visible column.
        tickerState.tickAccumulatorSeconds = 0.0;
    }

    swarm.AnimateDrones();
}

void Runner::DrawMessageTickerPanel() {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float characterWidth = tickerFont != nullptr
                                     ? tickerFont->CalcTextSizeA(tickerFontSize, FLT_MAX, 0.0f, "M").x
                                     : 8.0f * imguiScale;
    const float requestedTickerWidth =
        characterWidth * static_cast<float>(std::max(1, tickerViewportColumns)) + style.WindowPadding.x * 2.0f;
    const float panelWidth = std::max(
        430.0f * imguiScale,
        requestedTickerWidth + style.WindowPadding.x * 4.0f);
    const float panelMargin = 20.0f * imguiScale;
    ImGui::SetNextWindowPos(
        ImVec2(
            std::max(panelMargin, static_cast<float>(GetScreenWidth()) - panelWidth - panelMargin),
            panelMargin),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(panelWidth, 0.0f), ImGuiCond_FirstUseEver);

    const ImGuiWindowFlags windowFlags = writeMode ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoInputs;
    if (!ImGui::Begin("Drone display", nullptr, windowFlags)) {
        ImGui::End();
        return;
    }

    // The old panel exposed character stations, source filters, gap cells,
    // and per-character pool diagnostics.  None of those matches the new
    // physical-column queue, so the operator-facing UI is intentionally much
    // smaller: type, choose lines, and see the calculated fleet capacity.
    {
        if (!writeMode) {
            ImGui::TextDisabled("Camera mode - press F1 to enter write mode.");
            ImGui::Separator();
        }

        ImGui::TextUnformatted("Drone display");
        if (ImGui::SmallButton("Lines -")) {
            tickerLineCount = std::max(1, tickerLineCount - 1);
            ApplySharedTickerGeometry();
        }
        ImGui::SameLine();
        ImGui::Text("%d line%s", tickerLineCount, tickerLineCount == 1 ? "" : "s");
        ImGui::SameLine();
        if (ImGui::SmallButton("Lines +")) {
            tickerLineCount = std::min(10, tickerLineCount + 1);
            ApplySharedTickerGeometry();
        }

        int droneCount = swarm.GetTotalDrones();
        if (ImGui::SliderInt("Drones", &droneCount, 1, 2500)) {
            swarm.SetDroneCount(droneCount);
            ApplySharedTickerGeometry();
        }
        const int calculatedColumns = swarm.GetOptimalDisplayWidthForLines(tickerLineCount);
        ImGui::TextDisabled(
            "Up to %d display column%s per line | %d drones/column planning cost",
            calculatedColumns,
            calculatedColumns == 1 ? "" : "s",
            swarm.GetAverageDronesPerColumn());
        ImGui::TextDisabled(
            "%d active display drones | %d queued in %d seven-high columns",
            swarm.GetActiveDisplayDroneCount(),
            swarm.GetQueuedDroneCount(),
            swarm.GetQueueColumnCount());
        ImGui::TextDisabled("Dense glyphs reserve complete letters; unused capacity stays queued.");
        ImGui::TextDisabled(
            "%s: queue -> right edge -> left edge -> queue",
            swarm.IsTypingDisplayActive() ? "Typing live" : "Looping");

        if (ImGui::CollapsingHeader("Spacing", ImGuiTreeNodeFlags_DefaultOpen)) {
            int wordGapColumns = swarm.GetWordGapColumns();
            if (ImGui::SliderInt("Word gap (physical columns)", &wordGapColumns, 1, 16)) {
                swarm.SetWordGapColumns(wordGapColumns);
            }
            ImGui::TextDisabled("Blank seven-high columns between words. Larger values give words more room.");

            int messageGap = static_cast<int>(tickerBuildConfig.gapCharacters);
            if (ImGui::SliderInt("Gap between messages", &messageGap, 1, 24)) {
                tickerBuildConfig.gapCharacters = static_cast<std::size_t>(messageGap);
            }
            ImGui::TextDisabled("Each message-gap unit uses the word-gap setting above.");
        }

        if (ImGui::CollapsingHeader("Users", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::PushItemWidth(-150.0f * imguiScale);
            ImGui::InputText(
                "New user",
                &newUserName,
                ImGuiInputTextFlags_CallbackCharFilter,
                FilterTickerCharacter);
            ImGui::PopItemWidth();
            ImGui::SameLine();
            ImGui::ColorEdit4("New user color", newUserColor, ImGuiColorEditFlags_NoInputs);
            if (ImGui::Button("Add user")) {
                const message_ticker::UserId added = swarm.AddUser(newUserName, ToRgba8(newUserColor));
                if (added != 0) {
                    newUserName.clear();
                    activeUserId = added;
                }
            }

            message_ticker::UserId removeUserRequested = 0;
            for (const auto& user : swarm.GetUsers()) {
                if (!user.active) {
                    continue;
                }

                const float userColor[] = {
                    static_cast<float>(user.color.r) / 255.0f,
                    static_cast<float>(user.color.g) / 255.0f,
                    static_cast<float>(user.color.b) / 255.0f,
                    static_cast<float>(user.color.a) / 255.0f,
                };
                float editedColor[] = {userColor[0], userColor[1], userColor[2], userColor[3]};
                ImGui::PushID(static_cast<int>(user.id));
                ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
                ImGui::TextUnformatted(user.displayName.c_str());
                ImGui::PopStyleColor();
                ImGui::SameLine();
                if (ImGui::ColorEdit4("Color", editedColor, ImGuiColorEditFlags_NoInputs)) {
                    swarm.UpsertUser({user.id, user.displayName, ToRgba8(editedColor), true});
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Remove")) {
                    removeUserRequested = user.id;
                }
                ImGui::PopID();
            }

            ImGui::TextDisabled("Removing a user keeps their existing messages in the loop history.");
            if (removeUserRequested != 0 && swarm.RemoveUser(removeUserRequested)) {
                message_ticker::ClearTypingFor(tickerState.typingPresence, removeUserRequested);
                if (activeUserId == removeUserRequested) {
                    activeUserId = 0;
                    composeBuffer.clear();
                }
                RefreshTypingPresence();
            }
        }

        ImGui::Separator();
        ImGui::TextUnformatted("Compose");
        const auto& compactUsers = swarm.GetUsers();
        const message_ticker::UserProfile* compactSelected = FindUser(compactUsers, activeUserId);
        if (!IsActiveUser(compactSelected)) {
            const auto firstActive = std::find_if(compactUsers.begin(), compactUsers.end(), [](const auto& user) {
                return user.active;
            });
            activeUserId = firstActive == compactUsers.end() ? 0 : firstActive->id;
            compactSelected = FindUser(compactUsers, activeUserId);
        }
        const bool canCompose = IsActiveUser(compactSelected);
        if (ImGui::BeginCombo("Author", canCompose ? compactSelected->displayName.c_str() : "No active user")) {
            for (const auto& user : compactUsers) {
                if (!user.active) {
                    continue;
                }
                const bool selected = user.id == activeUserId;
                ImGui::PushID(static_cast<int>(user.id));
                ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
                if (ImGui::Selectable(user.displayName.c_str(), selected)) {
                    activeUserId = user.id;
                    composeBuffer.clear();
                }
                ImGui::PopStyleColor();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }

        ImGui::BeginDisabled(!canCompose);
        ImGui::PushItemWidth(-70.0f * imguiScale);
        const bool submitted = ImGui::InputText(
            "##compose-message",
            &composeBuffer,
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCharFilter,
            FilterTickerCharacter);
        const bool draftChanged = ImGui::IsItemEdited();
        ImGui::PopItemWidth();
        ImGui::SameLine();
        const bool sendClicked = ImGui::Button("Send");
        ImGui::EndDisabled();

        if (canCompose && draftChanged) {
            message_ticker::NoteTyping(tickerState.typingPresence, activeUserId, composeBuffer, GetTime());
            RefreshTypingPresence();
        }
        if (canCompose && (submitted || sendClicked)) {
            const std::string submittedText = composeBuffer;
            // Snapshot the live physical columns before storing/clearing the
            // input. The queue then moves that exact on-screen text left.
            swarm.BeginDisplayLoop();
            if (swarm.AppendMessage(activeUserId, submittedText, CurrentUnixMilliseconds()) != 0) {
                composeBuffer.clear();
                message_ticker::ClearTypingFor(tickerState.typingPresence, activeUserId);
                message_ticker::ClearTypingFor(tickerState, activeUserId);
                RefreshTypingPresence();
            } else {
                // An empty/invalid submission remains a live draft.
                swarm.SetLiveDraft(activeUserId, submittedText);
            }
        }

        if (ImGui::CollapsingHeader("Playback & safety")) {
            int idleMilliseconds = static_cast<int>(typingIdleSeconds * 1000.0);
            if (ImGui::SliderInt("Start scrolling after typing stops (ms)", &idleMilliseconds, 500, 10000)) {
                typingIdleSeconds = static_cast<double>(idleMilliseconds) / 1000.0;
            }
            ImGui::TextDisabled("The live text stays on display for this pause, then begins moving left in the loop.");
            int tickMilliseconds = static_cast<int>(tickerMotion.tickIntervalSeconds * 1000.0);
            if (ImGui::SliderInt("Loop step (ms)", &tickMilliseconds, 50, 2000)) {
                tickerMotion.tickIntervalSeconds = static_cast<double>(tickMilliseconds) / 1000.0;
            }
            int columnsPerMove = static_cast<int>(tickerMotion.charactersPerTick);
            if (ImGui::SliderInt("Columns per move", &columnsPerMove, 1, 6)) {
                tickerMotion.charactersPerTick = static_cast<std::size_t>(columnsPerMove);
            }
            ImGui::Checkbox("Pause loop", &tickerMotion.paused);
            bool showDisplayGrid = swarm.IsDisplayGridVisible();
            if (ImGui::Checkbox("Show physical grid (F6)", &showDisplayGrid)) {
                swarm.SetDisplayGridVisible(showDisplayGrid);
            }
            if (swarm.HasProximityViolations()) {
                ImGui::TextColored(
                    ImVec4(1.0f, 0.25f, 0.25f, 1.0f),
                    "Proximity: %d violation(s), closest %.2f m",
                    swarm.GetProximityViolationCount(),
                    swarm.GetMinPairwiseDistance());
            } else if (swarm.GetMinPairwiseDistance() >= 0.0f) {
                ImGui::TextColored(
                    ImVec4(0.25f, 1.0f, 0.35f, 1.0f),
                    "Proximity: OK, closest %.2f m",
                    swarm.GetMinPairwiseDistance());
            } else {
                ImGui::TextDisabled("Proximity: n/a while grounded");
            }
        }

        if (ImGui::CollapsingHeader("Messages in loop")) {
            tickerBuildConfig.selection.mode = message_ticker::TickerMode::Global;
            int messageCount = static_cast<int>(tickerBuildConfig.selection.globalCount);
            if (ImGui::SliderInt("Recent messages", &messageCount, 1, 12)) {
                tickerBuildConfig.selection.globalCount = static_cast<std::size_t>(messageCount);
            }
            ImGui::TextDisabled("Names stay in history so display columns are reserved for text.");
            message_ticker::MessageId deleteRequested = 0;
            if (ImGui::BeginChild(
                    "QueueMessageHistory",
                    ImVec2(0.0f, 110.0f * imguiScale),
                    ImGuiChildFlags_Borders,
                    ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
                for (auto message = swarm.GetMessages().rbegin(); message != swarm.GetMessages().rend(); ++message) {
                    const message_ticker::UserProfile* user = FindUser(compactUsers, message->authorId);
                    const ImVec4 color = user != nullptr
                                             ? message_ticker::ToImGuiColor(user->color)
                                             : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
                    ImGui::PushID(static_cast<int>(message->id));
                    ImGui::TextColored(color, "%s", message->text.c_str());
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Delete")) {
                        deleteRequested = message->id;
                    }
                    ImGui::PopID();
                }
                ImGui::EndChild();
            }
            if (deleteRequested != 0) {
                swarm.DeleteMessage(deleteRequested);
            }
        }

        ApplySharedTickerGeometry();
        tickerBuildConfig.showAuthorNames = false;
        tickerBuildConfig.minimumVisibleCellCount = swarm.GetTickerViewportCharacterCapacity();
        message_ticker::EnsureTickerReel(
            tickerState,
            swarm.GetMessages(),
            swarm.GetUsers(),
            swarm.GetMessageRevision(),
            swarm.GetUserPresentationRevision(),
            tickerBuildConfig);
        if (swarm.SetTickerReelView(tickerState)) {
            tickerState.tickAccumulatorSeconds = 0.0;
        }

        ImGui::End();
        return;
    }

// Retired station-based ticker controls. The compact panel above is the sole
// operator UI for the physical-column queue.
#if 0
    if (!writeMode) {
        ImGui::TextDisabled("Camera mode - press F1 to enter write mode.");
        ImGui::Separator();
    }

    const auto& users = swarm.GetUsers();
    const message_ticker::UserProfile* selectedUser = FindUser(users, activeUserId);
    if (!IsActiveUser(selectedUser)) {
        const auto firstActive = std::find_if(users.begin(), users.end(), [](const auto& user) {
            return user.active;
        });
        activeUserId = firstActive == users.end() ? 0 : firstActive->id;
    }

    ImGui::TextUnformatted("Users");
    ImGui::PushItemWidth(-1.0f);
    ImGui::InputText("New user", &newUserName, ImGuiInputTextFlags_CallbackCharFilter, FilterTickerCharacter);
    ImGui::PopItemWidth();
    ImGui::ColorEdit4("User color", newUserColor, ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine();
    if (ImGui::Button("Add user")) {
        const message_ticker::UserId added = swarm.AddUser(newUserName, ToRgba8(newUserColor));
        if (added != 0) {
            newUserName.clear();
            activeUserId = added;
        }
    }

    message_ticker::UserId removeUserRequested = 0;
    for (const auto& user : users) {
        if (!user.active) {
            continue;
        }
        ImGui::PushID(static_cast<int>(user.id));
        ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
        ImGui::TextUnformatted(user.displayName.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) {
            removeUserRequested = user.id;
        }
        ImGui::PopID();
    }
    ImGui::TextDisabled("Removing a user hides the profile but preserves its message history.");
    if (removeUserRequested != 0 && swarm.RemoveUser(removeUserRequested)) {
        tickerBuildConfig.selection.specificUserIds.erase(
            std::remove(
                tickerBuildConfig.selection.specificUserIds.begin(),
                tickerBuildConfig.selection.specificUserIds.end(),
                removeUserRequested),
            tickerBuildConfig.selection.specificUserIds.end());
        if (historyFilterUserId == removeUserRequested) {
            historyFilterUserId.reset();
        }
        message_ticker::ClearTypingFor(tickerState.typingPresence, removeUserRequested);
        if (activeUserId == removeUserRequested) {
            activeUserId = 0;
            composeBuffer.clear();
        }
        RefreshTypingPresence();
    }

    ImGui::Separator();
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
            if (!user.active) {
                continue;
            }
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
    if (ImGui::SliderInt("Tick interval (ms)", &tickMilliseconds, 100, 3000)) {
        tickerMotion.tickIntervalSeconds = static_cast<double>(tickMilliseconds) / 1000.0;
    }
    int gapCharacters = static_cast<int>(tickerBuildConfig.gapCharacters);
    if (ImGui::SliderInt("Message gap", &gapCharacters, 1, 24)) {
        tickerBuildConfig.gapCharacters = static_cast<std::size_t>(gapCharacters);
    }
    bool tickerGeometryChanged = false;
    if (ImGui::Checkbox("Auto-fit width to drone count", &autoFitTickerWidth)) {
        tickerGeometryChanged = true;
    }
    if (autoFitTickerWidth) {
        ImGui::TextDisabled(
            "Ticker width: %d character station(s) per line (auto)",
            swarm.GetOptimalDisplayWidthForLines(tickerLineCount));
        ImGui::SameLine();
        if (ImGui::SmallButton("Fit now")) {
            tickerGeometryChanged = true;
        }
    } else if (ImGui::SliderInt("Ticker width (character stations)", &tickerViewportColumns, 1, 180)) {
        const float revisedTickerWidth =
            characterWidth * static_cast<float>(tickerViewportColumns) + style.WindowPadding.x * 4.0f;
        ImGui::SetWindowSize(ImVec2(
            std::max(430.0f * imguiScale, revisedTickerWidth),
            ImGui::GetWindowSize().y));
        tickerGeometryChanged = true;
    }
    if (ImGui::SliderInt("Ticker lines", &tickerLineCount, 1, 10)) {
        tickerGeometryChanged = true;
    }
    if (ImGui::Checkbox("Show user names in ticker", &showTickerUserNames)) {
        tickerGeometryChanged = true;
    }
    if (tickerGeometryChanged) {
        ApplySharedTickerGeometry();
    }
    ImGui::Checkbox("Pause ticker", &tickerMotion.paused);

    ImGui::Separator();
    ImGui::TextUnformatted("Drone display (shared ticker geometry)");
    int droneCount = swarm.GetTotalDrones();
    if (ImGui::SliderInt("Drone count", &droneCount, 1, 2500)) {
        swarm.SetDroneCount(droneCount);
        ApplySharedTickerGeometry();
    }
    bool showDisplayGrid = swarm.IsDisplayGridVisible();
    if (ImGui::Checkbox("Show display grid (F6)", &showDisplayGrid)) {
        swarm.SetDisplayGridVisible(showDisplayGrid);
    }
    const int requestedStations = swarm.GetTickerColumns() * swarm.GetDisplayMaxLines();
    ImGui::TextDisabled(
        "Ready character stations: %d/%d | densest glyph needs %d drones",
        swarm.GetReadyCharacterSlotCount(),
        requestedStations,
        swarm.GetDronesPerCharacterSlot());
    ImGui::TextDisabled(
        "Physical F6 grid: %d CSV columns | max station: %d x %d",
        swarm.GetDisplayMaxWidth(),
        swarm.GetGlyphStationColumns(),
        swarm.GetFontRows());
    ImGui::TextDisabled(
        "Display formation: %d/%d drones in local pools (%d-%d per station; full grid needs %d)",
        swarm.GetAssignedDisplayDroneCount(),
        swarm.GetTotalDrones(),
        swarm.GetSmallestCharacterPoolSize(),
        swarm.GetLargestCharacterPoolSize(),
        swarm.GetRequiredDronesForFullGrid());
    if (swarm.GetReadyCharacterSlotCount() < requestedStations) {
        ImGui::TextDisabled("Every drone is assigned locally; add drones for more fully dense character stations.");
    }

    ImGui::TextUnformatted("Safety");
    if (swarm.GetMinPairwiseDistance() < 0.0f) {
        ImGui::TextDisabled("Proximity: n/a (swarm grounded)");
    } else if (swarm.HasProximityViolations()) {
        ImGui::TextColored(
            ImVec4(1.0f, 0.25f, 0.25f, 1.0f),
            "Proximity: %d violation(s), closest %.2f m",
            swarm.GetProximityViolationCount(),
            swarm.GetMinPairwiseDistance());
    } else {
        ImGui::TextColored(
            ImVec4(0.25f, 1.0f, 0.35f, 1.0f),
            "Proximity: OK, closest %.2f m",
            swarm.GetMinPairwiseDistance());
    }
    ImGui::TextUnformatted("Flight envelope");
    if (swarm.GetMinimumPlannedHeight() < 0.0f) {
        ImGui::TextDisabled("Max speed %.1f m/s | planned height: n/a (swarm grounded)", swarm.GetMaximumDroneSpeed());
    } else {
        ImGui::TextDisabled(
            "Max speed %.1f m/s | planned height: %.1f m to %.1f m",
            swarm.GetMaximumDroneSpeed(),
            swarm.GetMinimumPlannedHeight(),
            swarm.GetMaximumPlannedHeight());
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Compose");
    const message_ticker::UserProfile* activeUser = FindUser(users, activeUserId);
    const bool canCompose = IsActiveUser(activeUser);
    const char* activeUserName = canCompose ? activeUser->displayName.c_str() : "Add a user first";
    if (ImGui::BeginCombo("Author", activeUserName)) {
        for (const auto& user : users) {
            if (!user.active) {
                continue;
            }
            const bool isCurrent = user.id == activeUserId;
            ImGui::PushID(static_cast<int>(user.id));
            ImGui::PushStyleColor(ImGuiCol_Text, message_ticker::ToImGuiColor(user.color));
            if (ImGui::Selectable(user.displayName.c_str(), isCurrent)) {
                activeUserId = user.id;
                composeBuffer.clear();
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
            if (isCurrent) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::BeginDisabled(!canCompose);
    ImGui::PushItemWidth(-72.0f * imguiScale);
    const bool submitted = ImGui::InputText(
        "##compose-message",
        &composeBuffer,
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCharFilter,
        FilterTickerCharacter);
    const bool draftChanged = ImGui::IsItemEdited();
    ImGui::PopItemWidth();
    ImGui::SameLine();
    const bool sendClicked = ImGui::Button("Send");
    ImGui::EndDisabled();

    if (canCompose && draftChanged) {
        message_ticker::NoteTyping(tickerState.typingPresence, activeUserId, composeBuffer, GetTime());
        RefreshTypingPresence();
    }
    if (canCompose && (submitted || sendClicked)) {
        if (swarm.AppendMessage(activeUserId, composeBuffer, CurrentUnixMilliseconds()) != 0) {
            composeBuffer.clear();
            message_ticker::ClearTypingFor(tickerState.typingPresence, activeUserId);
            message_ticker::ClearTypingFor(tickerState, activeUserId);
            RefreshTypingPresence();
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
            ImVec2(0.0f, 130.0f * imguiScale),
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
        // Apply changes made by this panel in the same frame so the cached
        // reel and non-owning physical view can never lag behind the shared
        // width/line controls.
        ApplySharedTickerGeometry();
        const message_ticker::ImGuiTickerLayout layout = message_ticker::MeasureMessageTicker(
            tickerFont,
            tickerFontSize,
            tickerBuildConfig.geometry,
            requestedTickerWidth);
        tickerBuildConfig.minimumVisibleCellCount = swarm.GetTickerViewportCharacterCapacity();

        message_ticker::EnsureTickerReel(
            tickerState,
            swarm.GetMessages(),
            swarm.GetUsers(),
            swarm.GetMessageRevision(),
            swarm.GetUserPresentationRevision(),
            tickerBuildConfig);
        // Bind immediately after EnsureTickerReel: a rebuild may replace the
        // vector behind the non-owning drone view even when its size is the
        // same. SetTickerReelView itself avoids target work when unchanged.
        if (swarm.SetTickerReelView(tickerState)) {
            tickerState.tickAccumulatorSeconds = 0.0;
        }
        ImGui::TextDisabled(
            "Ticker: %zu shared character stations, %zu lines",
            layout.geometry.charsPerLine,
            layout.geometry.lineCount);
        message_ticker::DrawMessageTickerFrame(swarm.GetTickerDisplayFrame(), layout);
    } else {
        ImGui::TextDisabled("Ticker font could not be loaded.");
    }

    ImGui::End();
#endif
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
        DrawText("F1 - Toggle Write / Camera Mode", x, y, FONT_NORMAL, GREEN); y += line;
        DrawText("TAB / assigned function keys work in both modes", x, y, FONT_NORMAL, GREEN); y += line;
        DrawText("Write Mode - Cursor visible, camera paused", x, y, FONT_NORMAL, GREEN); y += line;
        DrawText("Camera Mode - Cursor hidden, camera active", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("Message ticker panel drives the drone display", x, y, FONT_NORMAL, GREEN); y += line;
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
        DrawText("O / P - Decrease / Increase Display Lines", x, y, FONT_NORMAL, GREEN); y += line;
        DrawText("Display width is calculated from drone count and lines", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("- / = - Decrease / Increase Drone Count", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText(". / , - Decrease / Increase Light Spread", x, y, FONT_NORMAL, FONT_COLOR); y += line;
        DrawText("Page Up / Down - Scroll Chat History", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    }
    // Swarm Data
    DrawText(TextFormat("Drone Count : %d", swarm.GetTotalDrones()), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(TextFormat("Grid        : %d Rows x %d Columns", swarm.GetGridRows(), swarm.GetGridCols()), x, y, FONT_NORMAL, FONT_COLOR); y += line;
    DrawText(
        TextFormat(
            "Display Grid : up to %d Physical Columns | %d Lines (%d CSV Columns)",
            swarm.GetTickerColumns(),
            swarm.GetDisplayMaxLines(),
            swarm.GetDisplayMaxWidth()),
        x, y, FONT_NORMAL, GREEN);
    y += line;

    // Proximity safety check (Skybrush-style real-time proximity warning)
    if (swarm.GetMinPairwiseDistance() < 0.0f) {
        DrawText("Proximity   : n/a (swarm grounded)", x, y, FONT_NORMAL, FONT_COLOR); y += line;
    } else if (swarm.HasProximityViolations()) {
        DrawText(TextFormat("Proximity   : %d VIOLATION(S)! closest %.2fm", swarm.GetProximityViolationCount(), swarm.GetMinPairwiseDistance()),
            x, y, FONT_NORMAL, RED); y += line;
    } else {
        DrawText(TextFormat("Proximity   : OK, closest %.2fm", swarm.GetMinPairwiseDistance()), x, y, FONT_NORMAL, GREEN); y += line;
    }

    const float minimumPlannedHeight = swarm.GetMinimumPlannedHeight();
    if (minimumPlannedHeight < 0.0f) {
        DrawText(
            TextFormat("Flight      : max %.1f m/s | planned height n/a (grounded)", swarm.GetMaximumDroneSpeed()),
            x, y, FONT_NORMAL, FONT_COLOR);
    } else {
        DrawText(
            TextFormat(
                "Flight      : max %.1f m/s | planned height %.1f-%.1f m",
                swarm.GetMaximumDroneSpeed(),
                minimumPlannedHeight,
                swarm.GetMaximumPlannedHeight()),
            x, y, FONT_NORMAL, GREEN);
    }
    y += line;
    DrawText(
        TextFormat(
            "Display     : %d active | %d queued in %d seven-high columns (~%d drones/column)",
            swarm.GetActiveDisplayDroneCount(),
            swarm.GetQueuedDroneCount(),
            swarm.GetQueueColumnCount(),
            swarm.GetAverageDronesPerColumn()),
        x, y, FONT_NORMAL, GREEN);
    y += line;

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
    (int)(GetScreenHeight() * 0.6f + FONT_NORMAL + FONT_NORMAL), FONT_NORMAL, RED);
    }

    const char* modeText = writeMode
                               ? "Write mode : cursor visible / camera paused"
                               : "Camera mode : cursor hidden / camera active";
    DrawText(modeText, (GetScreenWidth() - MeasureText(modeText, FONT_NORMAL)) / 2,
        (int)(GetScreenHeight() * 0.6f + FONT_NORMAL), FONT_NORMAL, writeMode ? GREEN : WHITE);

    const char* displayTextStr = swarm.IsTypingDisplayActive()
                                     ? "Display : live typing (physical-column queue)"
                                     : "Display : right-to-left column loop (returns to queue)";
    DrawText(displayTextStr, (GetScreenWidth() - MeasureText(displayTextStr, FONT_NORMAL)) / 2,
        (int)(GetScreenHeight() * 0.6f), FONT_NORMAL, GREEN);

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
