/*  Author: Chang Oh
*  Advisor: Dr. Au
 *  File: Drones.cpp
 *  Description: allows drone creating, picking, and drawing
 */

#include "raylib.h"
#include "raymath.h"
#include "Drones.hpp"
#include "Settings.hpp"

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

void CreateDrones(int total, int colX, int rowZ)   // initialize drones
{
    drones.clear(); // clears vector memory
    drones.reserve(total);  // reserves drone memory to this capacity
    int count = 0;  // set drone count to 0
    // x and z follows by each grid which is spacing * index
    // x and z has spacing / 2 to offset onto center of cell
    // y has offset by radius to have it tangent to the ground
    for (int x = 0; x < colX; x++)
    {
        for (int z = 0; z < rowZ; z++)
        {
            if (count > total)  return; // total count met
            Drones drone { // drone struct initiated
                {(x * spacing) + (spacing / 2),radius,(z * spacing) + (spacing / 2)},
                {(x * spacing) + (spacing / 2),radius,(z * spacing) + (spacing / 2)}, false
            };
            drones.push_back(drone);    // add the drone struct to drones vector array
            count++;    // increase count
        }
    }
}

void DrawDrones() {
    // 4x4 matrix,
    // std::vector<Matrix> allTransforms;  // stores transforms
    allTransforms.clear();  // clears previous transforms and prevent creating trails
    allTransforms.reserve(drones.size());

    for (Drones& drone : drones) {
        Matrix transform = MatrixTranslate(drone.position.x, drone.position.y, drone.position.z);
        allTransforms.push_back(transform);
        if (drone.selected) {
            DrawModelWires(sphereModel, drone.position, 3, WHITE); // rare (0-1 drones), not instanced
        }
    }

    matInstances.maps[MATERIAL_MAP_DIFFUSE].color = ORANGE; // drone color for instances
    // sphereMesh - raw geometry
    // material struct holds shader, maps (diffuse, specular, normal), float params[4] multiuse value
    // matInstances - material used for shader e.g. color (diffuse)
    // allTransforms.data() - Matrix pointer used for individual spheres pos
    // allTransforms.size() - how many matrices in the array
    DrawMeshInstanced(sphereMesh, matInstances, allTransforms.data(), (int)allTransforms.size());
}

void MoveDrones() {

    if (IsKeyDown(KEY_T)) {
        for (Drones& drone : drones) {
            drone.position.y += 10 * GetFrameTime();
        }
    }
    else if (IsKeyDown(KEY_G)) {
        for (Drones& drone : drones) {
            drone.position.y -= 10 * GetFrameTime();
        }
    }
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
    int activeDroneCount = 0;
    int currentColumnOffset = 0;
    const int kDefaultCharWidth = 4; // fallback for characters missing from the CSV (e.g. space)

    // 1. Loop through typed characters
    for (char c : displayText) {

        // 2. Look up only this character's pixels (no full-table scan)
        auto pixelsIt = charPixelMap.find(c);
        if (pixelsIt != charPixelMap.end()) {
            for (const auto& pixel : pixelsIt->second) {
                if (pixel.droneOn && activeDroneCount < totalDrones) {
                    float invertedRow = gridHeight - pixel.rowIndex;
                    float centeredLength = (spacing * invertedRow) - (spacing / 2.0f);
                    float targetX = (spacing / 2.0f) + (spacing * (currentColumnOffset + pixel.colIndex));
                    float targetY = minHeight + (centeredLength * cos(angle));
                    float targetZ = centeredLength * sin(angle);

                    drones[activeDroneCount].targetPosition = {targetX, targetY, targetZ};
                    activeDroneCount++;
                }
            }
        }

        // 3. Look up this character's true width (falls back if not found)
        auto widthIt = charWidthMap.find(c);
        int characterWidth = (widthIt != charWidthMap.end()) ? widthIt->second : kDefaultCharWidth;

        currentColumnOffset += characterWidth;
    }

    // 4. Send unused drones back to a neat grid on the ground
    for (int i = activeDroneCount; i < totalDrones; i++) {
        int unusedIndex = i - activeDroneCount;
        int row = unusedIndex / totalDroneColumn;
        int col = unusedIndex % totalDroneColumn;

        float targetX = spacing / 2 + col * spacing;
        float targetY = 0.0f;
        float targetZ = spacing / 2 + (row * spacing);

        drones[i].targetPosition = { targetX, targetY, targetZ };
    }
}
