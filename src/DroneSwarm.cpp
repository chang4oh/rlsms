#include "DroneSwarm.h"
#include "raymath.h"
#include <fstream>
#include <sstream>
#include <iostream>

DroneSwarm::DroneSwarm() :
    totalDrones(100), totalDroneRow(10), totalDroneColumn(10),
    activeDroneLimit(0), activeDroneCount(0), isSwarmActive(false),
    speedLiftoff(1.0f), speedFlight(4.0f), speedLanding(1.5f), lightSpread(1.0f),
    currentLightColor(ORANGE), displayLightColor(MAGENTA),
    spacing(1.5f), radius(0.25f), gridLines(3), gridWidth(35.0f), gridHeight(21.0f),
    groundOffset({0.0f, 0.0f, 0.0f}), displayOffset({0.0f, 10.0f, 0.0f}), displayRotation({0.0f, 0.0f, 0.0f})
{}

DroneSwarm::~DroneSwarm() {
    UnloadModel(sphereModel);
}

void DroneSwarm::InitializeGraphics(Shader shader, float droneSpacing, float droneRadius, int slices) {
    spacing = droneSpacing;
    radius = droneRadius;
    sphereMesh = GenMeshSphere(radius, slices, slices);
    sphereModel = LoadModelFromMesh(sphereMesh);
    sphereModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;

    matInstances = LoadMaterialDefault();
    matInstances.shader = shader;
    matInstances.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
}

void DroneSwarm::CreateDrones(int totalCol, int totalRow) {
    totalDroneColumn = totalCol;
    totalDroneRow = totalRow;
    totalDrones = totalCol * totalRow;

    drones.clear();
    drones.reserve(totalDrones);

    for (int z = 0; z < totalDroneRow; z++) {
        for (int x = 0; x < totalDroneColumn; x++) {
            float homeX = (x * spacing) + (spacing / 2.0f);
            float homeY = radius;
            float homeZ = (z * spacing) + (spacing / 2.0f);

            drones.emplace_back(Vector3{homeX, homeY, homeZ});
        }
    }
    activeDroneLimit = totalDrones;
}

Matrix DroneSwarm::GetDisplayTransform() const {
    Matrix rot = MatrixRotateXYZ(displayRotation);
    Matrix trans = MatrixTranslate(displayOffset.x, displayOffset.y, displayOffset.z);
    return MatrixMultiply(rot, trans);
}

void DroneSwarm::AssignDroneTargets() {
    // [ANNOTATION]
    // Reset the counter every time we type or move the grid.
    // This allows us to re-evaluate exactly how many drones are needed for the current text.
    activeDroneCount = 0;
    const int kDefaultCharWidth = 4;

    // Grab the 3D position and rotation of the display grid
    Matrix transform = GetDisplayTransform();

    // Process raw text into perfectly wrapped 2D strings
    std::vector<std::string> displayLines = GetWrappedDisplayLines();

    // -------------------------------------------------------------
    // 1. ASSIGN TARGETS FOR TEXT DRONES
    // -------------------------------------------------------------
    for (int i = 0; i < displayLines.size(); i++) {
        std::string textStr = displayLines[i];
        int currentColumnOffset = 0;

        // Calculate Y position for this line (Highest index is bottom line)
        float localY = ((gridLines - 1) - i) * (7 * spacing);

        for (char c : textStr) {
            auto pixelsIt = charPixelMap.find(c);
            if (pixelsIt != charPixelMap.end()) {
                for (const auto& pixel : pixelsIt->second) {

                    // Limit constraint - ensure we don't exceed total drones
                    if (pixel.droneOn && activeDroneCount < totalDrones && activeDroneCount < activeDroneLimit) {

                        // Map 2D pixel to local 3D display grid space
                        float invertedRow = 7 - pixel.rowIndex;
                        float localX = (spacing / 2.0f) + (spacing * (currentColumnOffset + pixel.colIndex));
                        float finalLocalY = localY + ((spacing * invertedRow) - (spacing / 2.0f));

                        Vector3 localPos = { localX, finalLocalY, 0.0f };

                        // [ANNOTATION] THE CONSTRAINT FIX
                        // We must enforce the isSwarmActive constraint on text drones too!
                        if (isSwarmActive) {
                            // Swarm is flying: Go to the display grid
                            drones[activeDroneCount].SetTargetPosition(Vector3Transform(localPos, transform));
                        } else {
                            // Swarm is landed: Stay on the ground, even though you are an "active" text drone
                            Vector3 home = drones[activeDroneCount].GetHomePosition();
                            drones[activeDroneCount].SetTargetPosition({home.x + groundOffset.x, home.y + groundOffset.y, home.z + groundOffset.z});
                        }

                        activeDroneCount++;
                    }
                }
            }
            // Move offset for the next character
            auto widthIt = charWidthMap.find(c);
            currentColumnOffset += (widthIt != charWidthMap.end()) ? widthIt->second : kDefaultCharWidth;
        }
    }

    // -------------------------------------------------------------
    // 2. ASSIGN TARGETS FOR UNUSED DRONES
    // -------------------------------------------------------------
    for (int i = activeDroneCount; i < totalDrones; i++) {
        if (isSwarmActive) {
            // [ANNOTATION] Swarm is flying, so unused drones go to the airborne holding pattern behind the text
            int holdingCols = 30;
            float localX = (i % holdingCols) * spacing;
            float localY = (i / holdingCols) * spacing;
            float localZ = -15.0f * spacing;
            Vector3 localPos = { localX, localY, localZ };
            drones[i].SetTargetPosition(Vector3Transform(localPos, transform));
        } else {
            // [ANNOTATION] Swarm is landed, so unused drones stay on the ground
            Vector3 home = drones[i].GetHomePosition();
            drones[i].SetTargetPosition({home.x + groundOffset.x, home.y + groundOffset.y, home.z + groundOffset.z});
        }
    }
}

void DroneSwarm::AnimateDrones() {
    float frameTime = GetFrameTime();
    for (auto& drone : drones) {
        drone.Update(speedFlight, speedLanding, speedLiftoff, isSwarmActive, groundOffset, radius, frameTime);
    }
}

void DroneSwarm::DrawDrones() {
    std::vector<Matrix> displayTransforms;
    std::vector<Matrix> groundTransforms;

    displayTransforms.reserve(activeDroneCount);
    groundTransforms.reserve(drones.size() - activeDroneCount);

    for (int i = 0; i < drones.size(); i++) {
        Matrix scale = MatrixScale(lightSpread, lightSpread, lightSpread);
        Vector3 pos = drones[i].GetPosition();
        Matrix trans = MatrixTranslate(pos.x, pos.y, pos.z);
        Matrix finalTransform = MatrixMultiply(scale, trans);

        if (i < activeDroneCount) {
            displayTransforms.push_back(finalTransform);
        } else {
            groundTransforms.push_back(finalTransform);
        }

        if (drones[i].IsSelected()) {
            DrawModelWires(sphereModel, pos, 3, WHITE);
        }
    }

    if (!displayTransforms.empty()) {
        matInstances.maps[MATERIAL_MAP_DIFFUSE].color = displayLightColor;
        DrawMeshInstanced(sphereMesh, matInstances, displayTransforms.data(), (int)displayTransforms.size());
    }

    if (!groundTransforms.empty()) {
        matInstances.maps[MATERIAL_MAP_DIFFUSE].color = currentLightColor;
        DrawMeshInstanced(sphereMesh, matInstances, groundTransforms.data(), (int)groundTransforms.size());
    }
}

void DroneSwarm::DrawDisplayGrid() {
    Matrix transform = GetDisplayTransform();
    gridHeight = 7.0f * gridLines;

    for (int i = 0; i < gridWidth + 1; i++) {
        Vector3 startLocal = { spacing * i, 0.0f, 0.0f };
        Vector3 endLocal = { spacing * i, spacing * gridHeight, 0.0f };
        DrawLine3D(Vector3Transform(startLocal, transform), Vector3Transform(endLocal, transform), BLACK);
    }

    for (int j = 0; j < gridHeight + 1; j++) {
        Vector3 startLocal = { 0.0f, spacing * j, 0.0f };
        Vector3 endLocal = { gridWidth * spacing, spacing * j, 0.0f };
        DrawLine3D(Vector3Transform(startLocal, transform), Vector3Transform(endLocal, transform), BLACK);
    }
}

bool DroneSwarm::HandlePicking(Ray ray) {
    bool hitAnything = false;
    for (auto& drone : drones) drone.SetSelected(false);

    for (auto& drone : drones) {
        RayCollision collision = GetRayCollisionSphere(ray, drone.GetPosition(), radius * 3);
        if (collision.hit) {
            drone.SetSelected(true);
            hitAnything = true;
            break;
        }
    }
    return hitAnything;
}

// ================= Input Mutations =================

void DroneSwarm::ToggleSwarm() { isSwarmActive = !isSwarmActive; AssignDroneTargets(); }
void DroneSwarm::ResetGround() { groundOffset = {0,0,0}; AssignDroneTargets(); }
void DroneSwarm::ResetDisplay() { displayOffset = {0,10,0}; displayRotation = {0,0,0}; AssignDroneTargets(); }
void DroneSwarm::RandomizeColor() {
    displayLightColor = { (unsigned char)GetRandomValue(50, 255), (unsigned char)GetRandomValue(50, 255), (unsigned char)GetRandomValue(50, 255), 255 };
}

void DroneSwarm::AddDisplayOffset(Vector3 delta) { displayOffset = Vector3Add(displayOffset, delta); AssignDroneTargets(); }
void DroneSwarm::AddDisplayRotation(Vector3 delta) { displayRotation = Vector3Add(displayRotation, delta); AssignDroneTargets(); }
void DroneSwarm::AddGroundOffset(Vector3 delta) { groundOffset = Vector3Add(groundOffset, delta); AssignDroneTargets(); }
void DroneSwarm::AdjustGridWidth(int delta) {
    gridWidth += delta;
    if(gridWidth < 10) gridWidth = 10;
    AssignDroneTargets();
}
void DroneSwarm::AdjustGridLines(int delta) {
    gridLines += delta;
    if(gridLines < 1) gridLines = 1;
    AssignDroneTargets();
}
void DroneSwarm::AdjustDroneCount(int rowDelta) {
    totalDroneRow += rowDelta;
    if (totalDroneRow < 1) totalDroneRow = 1;
    CreateDrones(totalDroneColumn, totalDroneRow);
    AssignDroneTargets();
}
void DroneSwarm::AdjustLightSpread(float delta) {
    lightSpread += delta;
    if (lightSpread < 0.1f) lightSpread = 0.1f;
}

void DroneSwarm::ProcessTyping(int key) {
    displayText += (char)toupper(key);
    AssignDroneTargets();
}
void DroneSwarm::ProcessBackspace() {
    if (!displayText.empty()) {
        displayText.pop_back();
        AssignDroneTargets();
    }
}
void DroneSwarm::ProcessEnter() {
    if (!displayText.empty() && displayText.find_first_not_of(' ') != std::string::npos) {
        rawTextHistory.push_back(displayText);
        displayText = "";
        AssignDroneTargets();
    }
}

// ================= Data Loading & Wrap Logic =================

std::vector<std::string> DroneSwarm::ParseCSVLine(const std::string& line) {
    std::vector<std::string> result;
    std::string field;
    bool inQuotes = false;
    for (char c : line) {
        if (c == '"') inQuotes = !inQuotes;
        else if (c == ',' && !inQuotes) { result.push_back(field); field.clear(); }
        else field += c;
    }
    result.push_back(field);
    return result;
}

void DroneSwarm::LoadFontData(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) file.open("../" + filepath);
    if (!file.is_open()) return;

    std::string line;
    std::getline(file, line); // header

    while (std::getline(file, line)) {
        auto tokens = ParseCSVLine(line);
        if (tokens.size() < 9) continue;

        FontPixel pixel;
        std::string charField = tokens[1];
        if (!charField.empty() && charField.front() == '"' && charField.back() == '"')
            charField = charField.substr(1, charField.size() - 2);
        if (!charField.empty()) pixel.character = charField.back();

        pixel.rowIndex = std::stoi(tokens[5]);
        pixel.colIndex = std::stoi(tokens[6]);
        pixel.droneOn = (tokens[8] == "TRUE");
        fontData.push_back(pixel);
    }

    const int kCharSpacing = 1;
    for (const auto& pixel : fontData) {
        charPixelMap[pixel.character].push_back(pixel);
        int minWidthNeeded = pixel.colIndex + 1 + kCharSpacing;
        auto it = charWidthMap.find(pixel.character);
        if (it == charWidthMap.end() || minWidthNeeded > it->second) {
            charWidthMap[pixel.character] = minWidthNeeded;
        }
    }
}

std::vector<std::string> DroneSwarm::GetWrappedDisplayLines() {
    std::vector<std::string> wrappedLines;
    const int kDefaultCharWidth = 4;
    const int kSpaceWidth = 4;
    int pixelMaxWidth = gridWidth * spacing;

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

    for (const auto& historyStr : rawTextHistory) wrapString(historyStr);
    wrapString(displayText);

    while (wrappedLines.size() > gridLines) wrappedLines.erase(wrappedLines.begin());
    return wrappedLines;
}