#include "DroneSwarm.h"
#include "raymath.h"
#include <fstream>
#include <sstream>
#include <iostream>

DroneSwarm::DroneSwarm(int gridGroundSize, float gridSpacing) :
    totalDrones(1000), totalDroneRow(10), totalDroneColumn(10),
    activeDroneLimit(0), activeDroneCount(0), isSwarmActive(true),
    lightSpread(.5f), droneColor(BLACK), droneDisplayColor(WHITE),
    spacing(1.5f), radius(0.25f), gridLines(4), gridWidth(35), gridHeight(4),
    displayOffset({-26,20,-30}), displayRotation({40.0f * DEG2RAD, 0.0f, 0.0f}),
    activeUserTyping(0), guiDrones(250), guiLines(1), guiUsers(1), scrollX(-10.0f), scrollSpeed(15.0f)
{
    users.resize(5);
    users[0] = { GREEN, "READY U1" };
    users[1] = { RED, "READY U2" };
    users[2] = { BLUE, "READY U3" };
    users[3] = { YELLOW, "READY U4" };
    users[4] = { PURPLE, "READY U5" };

    rlImGuiSetup(true);
    ImGui::GetIO().FontGlobalScale = 2.0f;
}
DroneSwarm::~DroneSwarm() {
}

void DroneSwarm::InitializeGraphics(Shader shader, float droneSpacing, float droneRadius, int slices) {
    spacing = droneSpacing;
    radius = droneRadius;
    droneTexture = LoadTexture("resources/drone1.png");
    droneMesh = GenMeshSphere(radius, slices, slices);
    droneMaterial = LoadMaterialDefault();
    droneMaterial.shader = shader;
    droneMaterial.maps[MATERIAL_MAP_DIFFUSE].texture = droneTexture;
    droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    droneMaterial.shader.locs[SHADER_LOC_MAP_DIFFUSE] =
        GetShaderLocation(droneMaterial.shader, "texture0");
}

void DroneSwarm::CreateDrones(int rows, int cols) {
    drones.clear();
    totalDroneRow = rows;
    totalDroneColumn = cols;
    totalDrones = rows * cols;

    float halfWidth  = (cols - 1) * spacing * 0.5f;
    float halfDepth  = (rows - 1) * spacing * 0.5f;

    for (int r = 0; r < rows; r++) {
        float rowDelay = r * 1;
        for (int c = 0; c < cols; c++) {
            float homeX = c * spacing - halfWidth;
            float homeY = 0.0f + radius;
            float homeZ = r * spacing - halfDepth;
            drones.emplace_back(Vector3{ homeX, homeY, homeZ }, rowDelay);
        }
    }
}

Matrix DroneSwarm::GetDisplayTransform() const {
    Matrix rot = MatrixRotateXYZ(displayRotation);
    Matrix trans = MatrixTranslate(displayOffset.x, displayOffset.y, displayOffset.z);
    return MatrixMultiply(rot, trans);
}

void DroneSwarm::UpdateMatrixTargets(float dt) {
    scrollX += scrollSpeed * dt;
    int globalCharStep = (int)(scrollX * 0.03f);

    Matrix transform = GetDisplayTransform();

    if (guiLines < 1) guiLines = 1;
    int dronesPerLine = guiSlotsPerLine * 13;
    guiDrones = dronesPerLine * guiLines;
    if (guiDrones > totalDrones) guiDrones = totalDrones;

    std::vector<std::vector<std::pair<char, Color>>> physicalLines(guiLines);
    std::vector<bool> lineIsTyping(guiLines, false);

    for (int u = 0; u < guiUsers && u < users.size(); u++) {
        int targetLine = u % guiLines;

        if (!physicalLines[targetLine].empty()) {
            for(int s = 0; s < 3; s++) physicalLines[targetLine].push_back({' ', WHITE});
        }

        bool isLiveTyping = (u == activeUserTyping && !displayText.empty());
        std::string textToAdd = isLiveTyping ? displayText : users[u].message;
        Color userColor = users[u].color;

        for (char c : textToAdd) {
            physicalLines[targetLine].push_back({c, userColor});
        }

        if (isLiveTyping) lineIsTyping[targetLine] = true;
    }

    int currentDroneIdx = 0;

    for (int l = 0; l < guiLines; l++) {
        int textLen = physicalLines[l].empty() ? 0 : physicalLines[l].size();
        if (textLen == 0) continue;

        float startY = (guiLines - 1 - l) * 9.0f * spacing;
        int dronesAssignedToLine = 0;

        if (lineIsTyping[l]) {
            int estimatedChars = dronesPerLine / 13;
            if (estimatedChars < 1) estimatedChars = 1;

            float cursorX = estimatedChars * 6.0f * spacing;

            for (int i = textLen - 1; i >= 0 && dronesAssignedToLine < dronesPerLine; i--) {
                char c = physicalLines[l][i].first;
                Color cColor = physicalLines[l][i].second;
                int charW = charWidthMap.count(c) ? charWidthMap[c] : 4;

                float charStartX = cursorX - (charW * spacing);

                auto pixelsIt = charPixelMap.find(c);
                if (pixelsIt != charPixelMap.end()) {
                    for (const auto& pixel : pixelsIt->second) {
                        if (pixel.droneOn) {
                            if (dronesAssignedToLine < dronesPerLine && currentDroneIdx < drones.size() && currentDroneIdx < guiDrones) {
                                float localX = charStartX + (pixel.colIndex * spacing);
                                float localY = startY + ((7.0f - pixel.rowIndex) * spacing);

                                Vector3 localPos = { localX, localY, 0.0f };
                                Vector3 worldTarget = Vector3Transform(localPos, transform);

                                if (!isSwarmActive) worldTarget = drones[currentDroneIdx].GetHomePosition();
                                drones[currentDroneIdx].SetTargetPosition(worldTarget);

                                float dist = Vector3Distance(drones[currentDroneIdx].GetPosition(), worldTarget);
                                drones[currentDroneIdx].exceedsLimits =
                                    (drones[currentDroneIdx].currentSpeed > maxSpeedLimit ||
                                     drones[currentDroneIdx].currentAccelMag > maxAccelLimit);

                                if (drones[currentDroneIdx].exceedsLimits) {
                                    drones[currentDroneIdx].displayColor = RED;
                                } else if (dist > 0.2f) {
                                    drones[currentDroneIdx].displayColor = { 70, 70, 70, 255 };
                                } else {
                                    drones[currentDroneIdx].displayColor = cColor;
                                }

                                currentDroneIdx++;
                                dronesAssignedToLine++;
                            }
                        }
                    }
                }
                cursorX = charStartX - (1.0f * spacing);
            }
        } else {
            int startIdx = ((globalCharStep % textLen) + textLen) % textLen;
            float cursorX = 0.0f;
            int charOffset = 0;

            while (dronesAssignedToLine < dronesPerLine && charOffset < textLen + 30) {
                int cIdx = (startIdx + charOffset) % textLen;
                char c = physicalLines[l][cIdx].first;
                Color cColor = physicalLines[l][cIdx].second;
                int charW = charWidthMap.count(c) ? charWidthMap[c] : 4;

                auto pixelsIt = charPixelMap.find(c);
                if (pixelsIt != charPixelMap.end()) {
                    for (const auto& pixel : pixelsIt->second) {
                        if (pixel.droneOn) {
                            if (dronesAssignedToLine < dronesPerLine && currentDroneIdx < drones.size() && currentDroneIdx < guiDrones) {
                                float localX = cursorX + (pixel.colIndex * spacing);
                                float localY = startY + ((7.0f - pixel.rowIndex) * spacing);

                                Vector3 localPos = { localX, localY, 0.0f };
                                Vector3 worldTarget = Vector3Transform(localPos, transform);

                                if (!isSwarmActive) worldTarget = drones[currentDroneIdx].GetHomePosition();
                                drones[currentDroneIdx].SetTargetPosition(worldTarget);

                                float dist = Vector3Distance(drones[currentDroneIdx].GetPosition(), worldTarget);
                                drones[currentDroneIdx].exceedsLimits =
                                    (drones[currentDroneIdx].currentSpeed > maxSpeedLimit ||
                                     drones[currentDroneIdx].currentAccelMag > maxAccelLimit);

                                if (drones[currentDroneIdx].exceedsLimits) {
                                    drones[currentDroneIdx].displayColor = RED;
                                } else if (dist > 0.2f) {
                                    drones[currentDroneIdx].displayColor = { 70, 70, 70, 255 };
                                } else {
                                    drones[currentDroneIdx].displayColor = cColor;
                                }

                                currentDroneIdx++;
                                dronesAssignedToLine++;
                            }
                        }
                    }
                }
                cursorX += (charW + 1) * spacing;
                charOffset++;
            }
        }
    }

    for (int i = currentDroneIdx; i < drones.size(); i++) {
        Vector3 home = drones[i].GetHomePosition();
        drones[i].SetTargetPosition({home.x, home.y, home.z});

        drones[i].exceedsLimits = (drones[i].currentSpeed > maxSpeedLimit || drones[i].currentAccelMag > maxAccelLimit);
        if (drones[i].exceedsLimits) drones[i].displayColor = RED;
        else drones[i].displayColor = { 70, 70, 70, 255 };
    }
}

void DroneSwarm::AnimateDrones() {
    float frameTime = GetFrameTime();
    UpdateMatrixTargets(frameTime);
    for (auto& drone : drones) {
        drone.Update(isSwarmActive, frameTime);
    }
}

void DroneSwarm::DrawDrones() {
    std::unordered_map<unsigned int, std::vector<Matrix>> colorBatches;

    for (int i = 0; i < drones.size(); i++) {
        if (i >= guiDrones && isSwarmActive) continue;

        Matrix scale = MatrixScale(lightSpread, lightSpread, lightSpread);
        Vector3 pos = drones[i].GetPosition();
        Matrix trans = MatrixTranslate(pos.x, pos.y, pos.z);
        Matrix finalTransform = MatrixMultiply(scale, trans);

        Color c = drones[i].displayColor;
        unsigned int colorKey = (c.r << 24) | (c.g << 16) | (c.b << 8) | c.a;
        colorBatches[colorKey].push_back(finalTransform);
    }

    for (const auto& batch : colorBatches) {
        unsigned int k = batch.first;
        Color c = { (unsigned char)(k >> 24), (unsigned char)((k >> 16) & 0xFF),
                    (unsigned char)((k >> 8) & 0xFF), (unsigned char)(k & 0xFF) };

        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = c;
        DrawMeshInstanced(droneMesh, droneMaterial, batch.second.data(), (int)batch.second.size());
    }
}

void DroneSwarm::DrawDemonstrationUI() {
    ImGui::SetNextWindowSize(ImVec2(450, 700), ImGuiCond_FirstUseEver);
    ImGui::Begin("Swarm Control Center");

    if (ImGui::CollapsingHeader("Operation Controls", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button(isSwarmActive ? "LAND SWARM" : "LAUNCH SWARM", ImVec2(-1, 40))) {
            isSwarmActive = !isSwarmActive;
        }
        ImGui::Text("Scroll Speed (m/s)");
        ImGui::SliderFloat("##Scroll", &scrollSpeed, 0.0f, maxSpeedLimit);
    }

    if (ImGui::CollapsingHeader("Formation Setup", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Adjusting slots updates total drones.");

        if (ImGui::SliderInt("Lines", &guiLines, 1, 5)) {
            guiDrones = guiSlotsPerLine * 13 * guiLines;
        }
        if (ImGui::SliderInt("Character Slots/Line", &guiSlotsPerLine, 1, 50)) {
            guiDrones = guiSlotsPerLine * 13 * guiLines;
        }
        if (ImGui::SliderInt("Total Drones", &guiDrones, 13, totalDrones)) {
            guiSlotsPerLine = (guiDrones / guiLines) / 13;
            if (guiSlotsPerLine < 1) guiSlotsPerLine = 1;
        }
        ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "Current Active Drones: %d", guiDrones);
    }

    if (ImGui::CollapsingHeader("Kinematic Limits")) {
        ImGui::Text("Physical constraints (1 unit = 1 meter)");
        ImGui::SliderFloat("Max Speed (m/s)", &maxSpeedLimit, 5.0f, 50.0f);
        ImGui::SliderFloat("Max Accel (m/s^2)", &maxAccelLimit, 10.0f, 100.0f);
    }

    if (ImGui::CollapsingHeader("Active Users", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Active Typing User:");
        for (int i = 0; i < guiUsers; i++) {
            if (i > 0) ImGui::SameLine();
            ImGui::RadioButton(TextFormat("U%d", i + 1), &activeUserTyping, i);
        }

        if (ImGui::Button("Clear Active User Text", ImVec2(-1, 0))) {
            if (activeUserTyping < users.size()) {
                users[activeUserTyping].message = "";
            }
        }
    }

    if (ImGui::CollapsingHeader("Live Telemetry")) {
        ImGui::Text("Red text indicates safety limit exceeded.");
        ImGui::BeginChild("TelemetryList", ImVec2(0, 300), true);

        if (ImGui::BeginTable("DroneData", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("ID");
            ImGui::TableSetupColumn("Speed");
            ImGui::TableSetupColumn("Accel");
            ImGui::TableSetupColumn("Status");
            ImGui::TableHeadersRow();

            for (int i = 0; i < guiDrones && i < drones.size(); i++) {
                ImGui::TableNextRow();
                if (drones[i].exceedsLimits) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.2f, 0.2f, 1.0f));
                }

                ImGui::TableNextColumn(); ImGui::Text("#%d", i);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", drones[i].currentSpeed);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", drones[i].currentAccelMag);
                ImGui::TableNextColumn(); ImGui::Text(drones[i].exceedsLimits ? "EXCEEDED" : "OK");

                if (drones[i].exceedsLimits) ImGui::PopStyleColor();
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void DroneSwarm::DrawDisplayGrid() {
    if (!displayToggle) {
        Matrix transform = GetDisplayTransform();
        gridHeight = 7 * displayMaxLines;
        gridWidth = displayMaxWidth;
        for (int i = 0; i < gridWidth + 1; i++) {
            Vector3 startLocal = { spacing * i, 0.0f, 0.0f };
            Vector3 endLocal = { spacing * i, spacing * gridHeight, 0.0f };
            DrawLine3D(Vector3Transform(startLocal, transform), Vector3Transform(endLocal, transform), GREEN);
        }
        for (int j = 0; j < gridHeight + 1; j++) {
            Vector3 startLocal = { 0.0f, spacing * j, 0.0f };
            Vector3 endLocal = { gridWidth * spacing, spacing * j, 0.0f };
            DrawLine3D(Vector3Transform(startLocal, transform), Vector3Transform(endLocal, transform), GREEN);
        }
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

bool DroneSwarm::IsSwarmActive() { return isSwarmActive; }
void DroneSwarm::ToggleSwarmActive() { isSwarmActive = !isSwarmActive; }
void DroneSwarm::ResetGround() { scrollX = -10.0f; }
void DroneSwarm::ResetDisplay() {
    displayOffset = {-26,20,-30};
    displayRotation = {40 * DEG2RAD,0,0};
}
void DroneSwarm::RandomizeColor() { }
void DroneSwarm::AddDisplayOffset(Vector3 delta) { displayOffset = Vector3Add(displayOffset, delta); }
void DroneSwarm::AddDisplayRotation(Vector3 delta) { displayRotation = Vector3Add(displayRotation, delta); }
void DroneSwarm::AdjustGridWidth(int delta) { }
void DroneSwarm::AdjustGridLines(int delta) { }
void DroneSwarm::AdjustDroneCount(int rowDelta) { }
void DroneSwarm::AdjustLightSpread(float delta) {
    lightSpread += delta;
    if (lightSpread < 0.1f) lightSpread = 0.1f;
}
void DroneSwarm::ProcessTyping(int key) { displayText += (char)toupper(key); }
void DroneSwarm::ProcessBackspace() {
    if (!displayText.empty()) displayText.pop_back();
}
void DroneSwarm::ProcessEnter() {
    if (!displayText.empty()) {
        if (activeUserTyping < users.size()) {
            users[activeUserTyping].message = displayText;
        }
        displayText = "";
    }
}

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
    std::getline(file, line);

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
    const int kSpaceWidth = 4;

    auto wrapString = [&](const std::string& str) {
        if (str.empty()) {
            wrappedLines.push_back("");
            return;
        }
        std::stringstream ss(str);
        std::string word;
        std::string currentLine = "";
        int currentLineWidth = 0;

        while (ss >> word) {
            int wordWidth = 0;
            for (char c : word) wordWidth += charWidthMap.count(c) ? charWidthMap[c] : kSpaceWidth;
            if (wordWidth > displayMaxWidth) {
                for (char c : word) {
                    int charW = charWidthMap.count(c) ? charWidthMap[c] : kSpaceWidth;
                    if (currentLineWidth + charW > displayMaxWidth) {
                        wrappedLines.push_back(currentLine);
                        currentLine = std::string(1, c);
                        currentLineWidth = charW;
                    } else {
                        currentLine += c;
                        currentLineWidth += charW;
                    }
                }
                currentLine += " ";
                currentLineWidth += kSpaceWidth;
                continue;
            }
            if (currentLineWidth + wordWidth > displayMaxWidth && !currentLine.empty()) {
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

    int startIdx = std::max(0, (int)rawTextHistory.size() - displayMaxLines - scrollIndex);
    int endIdx = std::max(0, (int)rawTextHistory.size() - scrollIndex);
    for (int i = startIdx; i < endIdx; i++) wrapString(rawTextHistory[i]);
    wrapString(displayText);
    while (wrappedLines.size() > displayMaxLines) wrappedLines.erase(wrappedLines.begin());
    return wrappedLines;
}

void DroneSwarm::ScrollUp() {
    if (rawTextHistory.empty()) return;
    scrollIndex++;
    int maxScroll = (int)rawTextHistory.size() - 1;
    if (scrollIndex > maxScroll) scrollIndex = maxScroll;
}
void DroneSwarm::ScrollDown() {
    scrollIndex--;
    if (scrollIndex < 0) scrollIndex = 0;
}
void DroneSwarm::AdjustDisplayWidth(int amount) {}
void DroneSwarm::AdjustDisplayLines(int amount) {}