#pragma once
#include "raylib.h"
#include "raymath.h"
#include "rlights.h"
#include "MyCamera.h"
#include "DroneSwarm.h"

// Moved constants from Settings.hpp directly into Runner definition
constexpr int FONT_NORMAL = 32;
constexpr int WINDOW_WIDTH = 1920;
constexpr int WINDOW_HEIGHT = 1080;

class Runner {
private:
    MyCamera camera;
    DroneSwarm swarm;

    bool showInstructions = false; // Set to true if you want them visible on startup
    Shader shader;  // for drone
    Light light;    // for moon
    Vector3 lightPosition;  // for moon

    // load image
    Texture2D grassTexture;
    Texture2D moonTexture;
    // create geometry
    Mesh groundMesh;
    Mesh moonMesh;
    // load geometry
    Model groundModel;
    Model moonModel;


    int gridSize;   // width and length of grid
    float spacing;

    bool toggleCursor;  // tab to hide cursor
    bool toggleWrite; // F1 key
    bool boxSelected; // Tracks UI selection state

    void Initialize();  // initialize objects and variables
    void Update();  // key press or any update
    void Draw();    // draw shapes
    void Shutdown();    // deinitialize
    void HUD(); // displays data to screen

public:
    Runner();
    void Run();
};