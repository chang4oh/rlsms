#if defined(PLATFORM_WEB)
#define GLSL_VERSION 100
#else
#define GLSL_VERSION 330
#endif

#pragma once
#include "raylib.h"
#include "raymath.h"
#include "rlights.h"
#include "MyCamera.h"
#include "DroneSwarm.h"
#include "MessageTicker.h"

#include <optional>
#include <string>

struct ImFont;

class Runner {
private:
    int FONT_NORMAL = 32;
    int WINDOW_WIDTH = 1920;
    int WINDOW_HEIGHT = 1080;

    // bloom drone
    RenderTexture2D glowTarget;
    RenderTexture2D sceneTarget;
    Shader bloomShader;
    int bloomSizeLoc;

    int planeMultiplier = 10;
    int gridGroundSize = 35 * planeMultiplier;   // width and length of grid
    float gridSpacing = 1.5f;   // important! have it above swarm, so it actually initializes for object

    MyCamera camera;
    DroneSwarm swarm;

    bool showInstructions = false; // Set to true if you want them visible on startup
    Shader shader{};  // for drone
    Light light{};    // for moon
    Vector3 lightPosition;  // for moon

    // skybox
    Mesh starCube;
    Model starSkybox;
    int timerLoc;

    // load image
    Texture2D grassTexture{};
    Texture2D moonTexture{};
    // create geometry
    Mesh groundMesh{};
    Mesh moonMesh{};
    // load geometry
    Model groundModel{};
    Model moonModel{};

    bool boxSelected; // Tracks UI selection state
    // F1 is the sole mode switch: write mode owns the visible cursor and
    // pauses scene/camera input; camera mode hides the cursor and releases
    // those controls back to the 3D view.
    bool writeMode = false;

    // Dear ImGui ticker state persists across frames. It is a cache/view over
    // DroneSwarm's message store, never another message store.
    message_ticker::TickerState tickerState;
    message_ticker::TickerBuildConfig tickerBuildConfig;
    message_ticker::TickerMotion tickerMotion;
    message_ticker::UserId activeUserId = 1;
    std::optional<message_ticker::UserId> historyFilterUserId;
    std::optional<message_ticker::TypingPresence> currentTypingPresence;
    std::string composeBuffer;
    std::string newUserName;
    float newUserColor[4]{0.35f, 0.75f, 1.0f, 1.0f};
    ImFont* tickerFont = nullptr;
    float tickerFontSize = 16.0f;
    float imguiScale = 1.0f;
    float imguiFontAtlasScale = 1.0f;
    // The physical display is sized in native seven-high CSV columns.  It
    // normally uses the CSV-derived capacity, but the operator can choose a
    // smaller width when a more compact formation is desired.
    int tickerViewportColumns = 1;
    int tickerLineCount = 1;
    bool autoFitTickerWidth = true;
    bool showTickerUserNames = false;
    static constexpr float kBaseImGuiFontSize = 13.0f;
    static constexpr float kBaseTickerFontSize = 16.0f;
    // Leave a readable three-second pause after the last keystroke before
    // the live draft hands off to the normal scrolling loop.
    double typingIdleSeconds = 3.0;
    static constexpr double kTypingDwellSeconds = 1.5;

    // Operator-tunable placement warnings, measured from the takeoff origin.
    // These are warnings only: they make an unsafe-looking placement obvious
    // without unexpectedly moving a live display.
    float placementWarningMinimumHeight = 5.0f;
    float placementWarningMaximumHeight = 80.0f;
    float placementWarningMaximumDistance = 75.0f;

    void Initialize();  // initialize objects and variables

    void Shutdown();    // deinitialize
    void HUD(); // displays data to screen
    void DrawMessageTickerPanel();
    float GetDesiredImGuiScale() const;
    float GetMaximumImGuiScale() const;
    void RefreshImGuiScale();
    void RefreshTypingPresence();
    void ApplySharedTickerGeometry();

public:
    void Update();  // key press or any update
    void Draw();    // draw shapes
    Runner();
    void Run();
#if defined(PLATFORM_WEB)
    static void UpdateDrawFrameWeb(void* runnerPtr);
#endif
};
