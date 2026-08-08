#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include "raylib.h"
#include "Drone.h"

struct FontPixel {
    char character;
    int rowIndex;
    int colIndex;
    bool droneOn;
};

// One pair of drones found closer together than the safety threshold during
// a ValidateSwarm() pass.
struct ProximityViolation {
    int droneA;
    int droneB;
    float distance;
};

class DroneSwarm {
private:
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

    // Safety / Validation (Skybrush-style real-time proximity check)
    float proximitySafetyFactor;   // safety distance = spacing * proximitySafetyFactor
    float minPairwiseDistance;     // closest pair found on the last ValidateSwarm() pass, -1 if unchecked
    std::vector<ProximityViolation> proximityViolations;

    // Scrolling ticker: fixed character "slots" scroll one character at a
    // time. Each slot owns a permanent block of drones, so a tick only ever
    // re-forms drones within their own slot instead of moving them across
    // the whole display - this is what keeps scrolling collision-safe by
    // construction rather than by after-the-fact checking.
    bool scrollModeActive;
    std::string scrollText;
    int scrollCharIndex;      // index of the character currently in slot 0
    float scrollTimer;        // seconds accumulated since the last tick
    float scrollTickInterval; // seconds between character shifts
    int scrollSlotCount;      // number of slots on the last AssignScrollTargets() pass

    int GetMaxPixelsPerChar() const;  // widest "on" pixel count across the loaded font, sets drones-per-slot
    int GetMaxCharWidth() const;      // widest character footprint, sets each slot's fixed pitch
    void AssignScrollTargets();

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

public:
    DroneSwarm(int gridGroundSize, float gridSpacing);
    ~DroneSwarm();

    void InitializeGraphics(Shader shader, float droneSpacing, float droneRadius, int slices);
    void LoadFontData(const std::string& filepath);

    bool IsSwarmActive();   // to check beginning of the program before write

    void CreateDrones(int totalCol, int totalRow);
    void AssignDroneTargets();
    void AnimateDrones();
    void ValidateSwarm(); // Skybrush-style real-time proximity check, run every frame from AnimateDrones()
    void ToggleScrollMode();
    void SetScrollText(const std::string& text);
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

    // Getters for the proximity safety check
    bool HasProximityViolations() const { return !proximityViolations.empty(); }
    int GetProximityViolationCount() const { return (int)proximityViolations.size(); }
    float GetMinPairwiseDistance() const { return minPairwiseDistance; }

    // Getters for the scrolling ticker
    bool IsScrollModeActive() const { return scrollModeActive; }
    int GetScrollSlotCount() const { return scrollSlotCount; }
};