/*
 *  File: Drones.cpp
 *  Description: allows drone creating, picking, and drawing
 */

#include "raylib.h"
#include "raymath.h"
#include "Drones.hpp"
#include "Settings.hpp"
#include "Runner.hpp"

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
        Matrix scale = MatrixScale(lightSpread, lightSpread, lightSpread);
        Matrix trans = MatrixTranslate(drones[i].position.x, drones[i].position.y, drones[i].position.z);
        Matrix finalTransform = MatrixMultiply(scale, trans); // Applies scaling, then positioning

        if (i < activeDroneCount) {
            displayTransforms.push_back(finalTransform);
        } else {
            groundTransforms.push_back(finalTransform);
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
    for (int i = 0; i < totalDrones; i++) {
        float currentSpeed = speedFlight; // Default to fast flight
        float distToGround = drones[i].position.y - groundOffset.y - radius;

        // Determine Speed State
        if (!isSwarmActive && distToGround < 10.0f) {
            currentSpeed = speedLanding; // Approaching ground -> slow down
        } else if (isSwarmActive && distToGround < 5.0f) {
            currentSpeed = speedLiftoff; // Leaving ground -> take off slowly
        }

        float frameSpeed = currentSpeed * GetFrameTime();

        drones[i].position.x = Lerp(drones[i].position.x, drones[i].targetPosition.x, frameSpeed);
        drones[i].position.y = Lerp(drones[i].position.y, drones[i].targetPosition.y, frameSpeed);
        drones[i].position.z = Lerp(drones[i].position.z, drones[i].targetPosition.z, frameSpeed);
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
    const int kDefaultCharWidth = 4;
    Matrix transform = GetDisplayTransform();

    // 1. Get the perfectly wrapped text for the current width
    std::vector<std::string> displayLines = GetWrappedDisplayLines();

    // 2. Draw the lines top-to-bottom
    for (int i = 0; i < displayLines.size(); i++) {
        std::string textStr = displayLines[i];
        int currentColumnOffset = 0;

        // Calculate Y position for this line (Highest index is bottom line)
        float localY = ((gridLines - 1) - i) * (7 * spacing); // Assumes font height is ~7 spacing units

        for (char c : textStr) {
            auto pixelsIt = charPixelMap.find(c);
            if (pixelsIt != charPixelMap.end()) {
                for (const auto& pixel : pixelsIt->second) {
                    if (pixel.droneOn && activeDroneCount < totalDrones && activeDroneCount < activeDroneLimit) {

                        float invertedRow = 7 - pixel.rowIndex; // Assuming 7 is char height
                        float localX = (spacing / 2.0f) + (spacing * (currentColumnOffset + pixel.colIndex));
                        float finalLocalY = localY + ((spacing * invertedRow) - (spacing / 2.0f));

                        Vector3 localPos = { localX, finalLocalY, 0.0f };
                        drones[activeDroneCount].targetPosition = Vector3Transform(localPos, transform);
                        activeDroneCount++;
                    }
                }
            }
            auto widthIt = charWidthMap.find(c);
            currentColumnOffset += (widthIt != charWidthMap.end()) ? widthIt->second : kDefaultCharWidth;
        }
    }

    // 3. Handle Unused Drones
    for (int i = activeDroneCount; i < totalDrones; i++) {
        if (isSwarmActive) {
            // FIXED AIRBORNE HOME: calculate pattern using absolute 'i' so they never shuffle
            int holdingCols = 30; // How wide the holding pattern is behind the display
            float localX = (i % holdingCols) * spacing;
            float localY = (i / holdingCols) * spacing;
            float localZ = -15.0f * spacing; // Push deep behind the display

            Vector3 localPos = { localX, localY, localZ };
            drones[i].targetPosition = Vector3Transform(localPos, transform);
        } else {
            drones[i].targetPosition = {
                drones[i].homePosition.x + groundOffset.x,
                drones[i].homePosition.y + groundOffset.y,
                drones[i].homePosition.z + groundOffset.z
            };
        }
    }
}

std::vector<std::string> GetWrappedDisplayLines() {
    std::vector<std::string> wrappedLines;
    const int kDefaultCharWidth = 4;
    const int kSpaceWidth = 4;
    int pixelMaxWidth = gridWidth * spacing; // Convert column width to pixel width

    // Lambda to process a single long string into multiple wrapped lines
    auto wrapString = [&](const std::string& str) {
        std::stringstream ss(str);
        std::string word;
        std::string currentLine = "";
        int currentLineWidth = 0;

        while (ss >> word) {
            int wordWidth = 0;
            for (char c : word) {
                auto widthIt = charWidthMap.find(c);
                wordWidth += (widthIt != charWidthMap.end()) ? widthIt->second : kDefaultCharWidth;
            }

            if (currentLineWidth + wordWidth > pixelMaxWidth && !currentLine.empty()) {
                wrappedLines.push_back(currentLine);
                currentLine = word + " ";
                currentLineWidth = wordWidth + kSpaceWidth;
            } else {
                currentLine += word + " ";
                currentLineWidth += wordWidth + kSpaceWidth;
            }
        }
        if (!currentLine.empty()) wrappedLines.push_back(currentLine);
    };

    // 1. Process all past exchanges
    for (const auto& historyStr : rawTextHistory) {
        wrapString(historyStr);
    }

    // 2. Process current typing
    wrapString(displayText);

    // 3. Keep only the bottom-most lines based on your gridLines limit
    while (wrappedLines.size() > gridLines) {
        wrappedLines.erase(wrappedLines.begin());
    }

    return wrappedLines;
}