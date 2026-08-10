#pragma once
#include <vector>
#include <string>
#include <cstdint>
#include <unordered_map>
#include "raylib.h"
#include "Drone.h"
#include "MessageTicker.h"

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

    // Font & Text
    std::vector<FontPixel> fontData;
    std::unordered_map<char, std::vector<FontPixel>> charPixelMap;
    std::unordered_map<char, int> charWidthMap;
    std::string displayText;

    // One source of truth for sent messages. The ticker, 3D history view and
    // ImGui log all derive from this vector; none keeps a second message list.
    std::vector<message_ticker::UserProfile> users;
    std::vector<message_ticker::ChatMessage> messages;
    std::uint64_t messageRevision = 0;
    std::uint64_t userPresentationRevision = 0;
    message_ticker::MessageId nextMessageId = 1;
    std::uint64_t nextMessageSequence = 1;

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

    // Message mutations live here so every derived view observes the same
    // change. `SetLiveDraft` is intentionally separate: it is unsent UI
    // state, not a second message store.
    void UpsertUser(message_ticker::UserProfile user);
    message_ticker::MessageId AppendMessage(
        message_ticker::UserId authorId,
        std::string text,
        std::int64_t sentAtUnixMilliseconds);
    bool UpdateMessageText(message_ticker::MessageId id, std::string text);
    bool DeleteMessage(message_ticker::MessageId id);
    void SetLiveDraft(std::string text);

    bool displayToggle = false;
    bool isSwarmActive;

    // Getters for HUD
    int GetTotalDrones() const { return totalDrones; }
    int GetGridRows() const { return totalDroneRow; }
    int GetGridCols() const { return totalDroneColumn; }
    std::string GetDisplayText() const { return displayText; }
    const std::vector<message_ticker::UserProfile>& GetUsers() const { return users; }
    const std::vector<message_ticker::ChatMessage>& GetMessages() const { return messages; }
    std::uint64_t GetMessageRevision() const { return messageRevision; }
    std::uint64_t GetUserPresentationRevision() const { return userPresentationRevision; }
    Matrix GetDisplayTransform() const;

    Vector3 GetDisplayOffset() const { return displayOffset; }
    Vector3 GetDisplayRotation() const { return displayRotation; }
    int GetDisplayMaxLines() const { return displayMaxLines; }
    int GetDisplayMaxWidth() const { return displayMaxWidth; }

    // Getters for the proximity safety check
    bool HasProximityViolations() const { return !proximityViolations.empty(); }
    int GetProximityViolationCount() const { return (int)proximityViolations.size(); }
    float GetMinPairwiseDistance() const { return minPairwiseDistance; }
};
