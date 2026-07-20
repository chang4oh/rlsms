/*
 *  File: Drones.cpp
 *  Description: allows drone creating, picking, and drawing
 */

#include "raylib.h"
#include "raymath.h"
#include "Drones.hpp"
#include "Settings.hpp"
#include "Runner.hpp"


// Initialize these new globals at the top of the file
int activeDroneLimit = 0; // Starts at 0 (all grounded)
Color currentLightColor = ORANGE;

void HandlePicking()    // allows picking drone
{
    // only allows left button click
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {

        // converts 2D mouse position into 3D ray using the camera's projection
        ray = GetScreenToWorldRay(GetMousePosition(), camera.GetCamera());

        // clears all drone selection
        for (Drones& drone : drones) drone.selected = false;

        // check for drone collisions
        for (Drones& drone : drones)
        {
            rayCollision = GetRayCollisionSphere(ray, drone.position, radius * 3);    // radius = .25 for drone, radius * 3 for collision detection
            if (rayCollision.hit) { drone.selected = true; return; } // only need to find one, after that stop
        }
    }
}


void CreateDrones(int total, int colX, int rowZ) {
    drones.clear();
    drones.reserve(total);
    int count = 0;

    for (int z = 0; z < rowZ; z++) { // Swapped loop order to populate row by row
        for (int x = 0; x < colX; x++) {
            if (count >= total) return;

            // Calculate base home position without the offset
            float homeX = (x * spacing) + (spacing / 2.0f);
            float homeY = radius;
            float homeZ = (z * spacing) + (spacing / 2.0f);

            Drones drone {
                {homeX, homeY, homeZ}, // position
                {homeX, homeY, homeZ}, // targetPosition
                false,
                {homeX, homeY, homeZ}  // homePosition
            };

            drones.push_back(drone);
            count++;
        }
    }

    // Default allow all drones to fly based on starting count
    activeDroneLimit = total;
}

// Add to the top of Drones.cpp with your other globals
int activeDroneCount = 0;
Color displayLightColor = MAGENTA; // Default starting color for text

void DrawDrones() {
    // Instead of one list, we make two to separate the colors
    std::vector<Matrix> displayTransforms;
    std::vector<Matrix> groundTransforms;

    displayTransforms.reserve(activeDroneCount);
    groundTransforms.reserve(drones.size() - activeDroneCount);

    for (int i = 0; i < drones.size(); i++) {
        Matrix transform = MatrixTranslate(drones[i].position.x, drones[i].position.y, drones[i].position.z);

        // Separate active (display) drones from inactive (ground) drones
        if (i < activeDroneCount) {
            displayTransforms.push_back(transform);
        } else {
            groundTransforms.push_back(transform);
        }

        if (drones[i].selected) {
            DrawModelWires(sphereModel, drones[i].position, 3, WHITE);
        }
    }

    // 1. Draw Display Drones with the displayLightColor
    if (!displayTransforms.empty()) {
        matInstances.maps[MATERIAL_MAP_DIFFUSE].color = displayLightColor;
        DrawMeshInstanced(sphereMesh, matInstances, displayTransforms.data(), (int)displayTransforms.size());
    }

    // 2. Draw Grounded Drones with the ground color (currentLightColor)
    if (!groundTransforms.empty()) {
        matInstances.maps[MATERIAL_MAP_DIFFUSE].color = currentLightColor;
        DrawMeshInstanced(sphereMesh, matInstances, groundTransforms.data(), (int)groundTransforms.size());
    }
}

void MoveDrones() {

    // if (IsKeyDown(KEY_T)) {
    //     for (Drones& drone : drones) {
    //         drone.position.y += 10 * GetFrameTime();
    //     }
    // }
    // else if (IsKeyDown(KEY_G)) {
    //     for (Drones& drone : drones) {
    //         drone.position.y -= 10 * GetFrameTime();
    //     }
    // }
}

void AnimateDrones() {
    float speed = 2.5f * GetFrameTime();
    for (int i = 0; i < totalDrones; i++) {

        drones[i].position.x = Lerp(drones[i].position.x, drones[i].targetPosition.x, speed);
        drones[i].position.y = Lerp(drones[i].position.y, drones[i].targetPosition.y, speed);
        drones[i].position.z = Lerp(drones[i].position.z, drones[i].targetPosition.z, speed);
    }
}

void LoadFontData() {
    std::ifstream file("drone_font_clean.csv");
    if (!file.is_open()) {
        file.open("../drone_font_clean.csv"); // Fallback for CLion debug folder
    }

    if (!file.is_open()) {
        TraceLog(LOG_ERROR, "CRITICAL ERROR: Could not find drone_font_clean.csv!");
        return; // Exit early
    }

    std::string line;

    // Skip the header line
    std::getline(file, line);

    while (std::getline(file, line)) {
        std::stringstream ss(line);
        std::string token;
        FontPixel pixel;

        int col = 0;
        while (std::getline(ss, token, ',')) {
            if (col == 1) {
                std::string cleanChar = "";
                for (char ch : token) {
                    if (ch != '"') cleanChar += ch;
                }
                if (!cleanChar.empty()) pixel.character = cleanChar[0];
            }
            if (col == 5) pixel.rowIndex = std::stoi(token);
            if (col == 6) pixel.colIndex = std::stoi(token);
            if (col == 8) {
                pixel.droneOn = (token.find("TRUE") != std::string::npos);
            }
            col++;
        }
        fontData.push_back(pixel);
    }

    // --- Precompute per-character pixel lists and widths ---
    const int kCharSpacing = 1; // gap between characters, in columns

    for (const auto& pixel : fontData) {
        charPixelMap[pixel.character].push_back(pixel);

        int minWidthNeeded = pixel.colIndex + 1 + kCharSpacing;
        auto it = charWidthMap.find(pixel.character);
        if (it == charWidthMap.end() || minWidthNeeded > it->second) {
            charWidthMap[pixel.character] = minWidthNeeded;
        }
    }
}

void AssignDroneTargets() {
    activeDroneCount = 0;
    int currentColumnOffset = 0;
    const int kDefaultCharWidth = 1;    // empty space and other non existing .csv font

    Matrix transform = GetDisplayTransform();

    // 1. Assign drones to text IF they are within the activeDroneLimit
    for (char c : displayText) {
        auto pixelsIt = charPixelMap.find(c);
        if (pixelsIt != charPixelMap.end()) {
            for (const auto& pixel : pixelsIt->second) {
                // Check if we haven't exceeded total drones OR the current liftoff limit
                if (pixel.droneOn && activeDroneCount < totalDrones && activeDroneCount < activeDroneLimit) {

                    float invertedRow = gridHeight - pixel.rowIndex;
                    float localX = (spacing / 2.0f) + (spacing * (currentColumnOffset + pixel.colIndex));
                    float localY = (spacing * invertedRow) - (spacing / 2.0f);
                    float localZ = 0.0f;

                    Vector3 localPos = { localX, localY, localZ };
                    drones[activeDroneCount].targetPosition = Vector3Transform(localPos, transform);

                    activeDroneCount++;
                }
            }
        }

        auto widthIt = charWidthMap.find(c);
        int characterWidth = (widthIt != charWidthMap.end()) ? widthIt->second : kDefaultCharWidth;
        currentColumnOffset += characterWidth;
    }

    // 2. Unused drones stay at their FIXED home position + ground offset
    for (int i = activeDroneCount; i < totalDrones; i++) {
        drones[i].targetPosition = {
            drones[i].homePosition.x + groundOffset.x,
            drones[i].homePosition.y + groundOffset.y,
            drones[i].homePosition.z + groundOffset.z
        };
    }
}