#pragma once
#include "raylib.h"
#include "raymath.h"
#include "rlights.h"
#include "MyCamera.h"
#include "DroneSwarm.h"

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

    //imgui
    int totalDroneLimit;
    int numLines;
    int numUsers;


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

    bool toggleCursor;  // tab to hide cursor
    bool toggleWrite; // F1 key
    bool boxSelected; // Tracks UI selection state

    void Initialize();  // initialize objects and variables
    void Update();  // key press or any update
    void Draw();    // draw shapes
    void Shutdown();    // deinitialize
    void DrawDemonstrationUI(); // displays data to screen

public:
    Runner();
    void Run();

};