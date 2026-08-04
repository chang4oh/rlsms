#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include "raylib.h"
#include "Drone.h"
#include "imgui.h"
#include "rlImGui.h"

struct UserData {
    Color color;
    std::string message;
};
struct FontPixel {
    char character;
    int rowIndex;
    int colIndex;
    bool droneOn;
};

class DroneSwarm {
private:
    std::vector<UserData> users;
    int guiDrones = 250;
    int guiLines = 1;
    int guiUsers = 1;
    float scrollX = 0.0f;
    float scrollSpeed = 15.0f;


    std::vector<Drone> drones;
    int gridGroundSize;   // width and length of grid
    float gridSpacing;


    int totalDrones;
    int totalDroneRow;
    int totalDroneColumn;
    int activeDroneLimit;
    int activeDroneCount;

    float lightSpread;

    Color droneColor;
    Color droneDisplayColor;

    // Display & Grid Config
    float spacing;
    float radius;
    int gridLines;
    float gridWidth;
    float gridHeight;

    Vector3 displayOffset;
    Vector3 displayRotation;

    // Font & Text
    std::vector<FontPixel> fontData;
    std::unordered_map<char, std::vector<FontPixel>> charPixelMap;
    std::unordered_map<char, int> charWidthMap;
    std::string displayText;
    std::vector<std::string> rawTextHistory;

    // Rendering Data
    Mesh droneMesh;
    Texture2D droneTexture;
    Material droneMaterial;

    int displayMaxLines = gridHeight;    // Replaces the hardcoded 5
    int displayMaxWidth = gridWidth;   // Replaces the hardcoded 80
    int scrollIndex = 0;

    std::vector<std::string> ParseCSVLine(const std::string& line);
    std::vector<std::string> GetWrappedDisplayLines();
    int activeUserTyping = 0;

public:
    std::string GetLiveTypingText() const { return displayText; }
    int GetActiveUserIndex() const { return activeUserTyping; }

    DroneSwarm(int gridGroundSize, float gridSpacing);
    ~DroneSwarm();

    // imgui
    void DrawGUI();
    void UpdateMatrixTargets(float dt);

    void InitializeGraphics(Shader shader, float droneSpacing, float droneRadius, int slices);
    void LoadFontData(const std::string& filepath);

    bool IsSwarmActive();   // to check beginning of the program before write

    void CreateDrones(int totalCol, int totalRow);
    void AnimateDrones();
    void DrawDrones();
    void DrawDisplayGrid();
    bool HandlePicking(Ray ray); // Returns true if a drone was picked

    // Input Handling / Mutations
    void ScrollUp();
    void ScrollDown();
    void AdjustDisplayWidth(int amount);
    void AdjustDisplayLines(int amount);

    void ToggleSwarmActive();
    void ResetGround();
    void ResetDisplay();
    void RandomizeColor();
    
    void AddDisplayOffset(Vector3 delta);
    void AddDisplayRotation(Vector3 delta);
    void AdjustGridWidth(int delta);
    void AdjustGridLines(int delta);
    void AdjustDroneCount(int rowDelta);
    void AdjustLightSpread(float delta);

    void ProcessTyping(int key);
    void ProcessBackspace();
    void ProcessEnter();

    bool displayToggle = false;
    bool isSwarmActive;

    // Getters for HUD
    int GetTotalDrones() const { return totalDrones; }
    int GetGridRows() const { return totalDroneRow; }
    int GetGridCols() const { return totalDroneColumn; }
    std::string GetDisplayText() const { return displayText; }
    Matrix GetDisplayTransform() const;

    Vector3 GetDisplayOffset() const { return displayOffset; }
    Vector3 GetDisplayRotation() const { return displayRotation; }
    int GetDisplayMaxLines() const { return displayMaxLines; }
    int GetDisplayMaxWidth() const { return displayMaxWidth; }
};