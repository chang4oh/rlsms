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

    Shader shader;
    Light light;
    Vector3 lightPosition;

    int gridSize;
    float spacing;

    bool tabPressed;
    bool toggleWrite;
    bool boxSelected; // Tracks UI selection state

    void Initialize();
    void Update();
    void Draw();
    void Shutdown();
    void DrawGround();
    void HUD();

public:
    Runner();
    void Run();
};