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

    // Dear ImGui ticker state persists across frames. It is a cache/view over
    // DroneSwarm's message store, never another message store.
    message_ticker::TickerState tickerState;
    message_ticker::TickerBuildConfig tickerBuildConfig;
    message_ticker::TickerMotion tickerMotion;
    message_ticker::UserId activeUserId = 1;
    std::optional<message_ticker::UserId> historyFilterUserId;
    std::string composeBuffer;
    ImFont* tickerFont = nullptr;
    float tickerFontSize = 16.0f;
    int tickerLineCount = 3;
    static constexpr double kTypingHoldSeconds = 0.9;

    void Initialize();  // initialize objects and variables
    void Update();  // key press or any update
    void Draw();    // draw shapes
    void Shutdown();    // deinitialize
    void HUD(); // displays data to screen
    void DrawMessageTickerPanel();

public:
    Runner();
    void Run();

};
