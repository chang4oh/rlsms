#include "DroneSwarm.h"
#include "raymath.h"
#include <fstream>
#include <sstream>
#include <iostream>

DroneSwarm::DroneSwarm(int gridGroundSize, float gridSpacing) :
    totalDrones(1000), totalDroneRow(10), totalDroneColumn(10),
    activeDroneLimit(0), activeDroneCount(0), isSwarmActive(true), // Start active
    lightSpread(.5f), droneColor(BLACK), droneDisplayColor(WHITE),
    spacing(1.5f), radius(0.25f), gridLines(4), gridWidth(35), gridHeight(4),
    displayOffset({-26,20,-30}), displayRotation({40.0f * DEG2RAD, 0.0f, 0.0f}),
    activeUserTyping(0), guiDrones(250), guiLines(1), guiUsers(1), scrollX(-10.0f), scrollSpeed(15.0f)
{
    // Initialize 5 users so "Different user doesn't display" is fixed
    users.resize(5);
    users[0] = { GREEN, "READY U1" };
    users[1] = { RED, "READY U2" };
    users[2] = { BLUE, "READY U3" };
    users[3] = { YELLOW, "READY U4" };
    users[4] = { PURPLE, "READY U5" };

    // Initialize normally
    rlImGuiSetup(true);

    // Scale all fonts globally to 1.5x their original size
    // This can be changed dynamically inside your game loop
    ImGui::GetIO().FontGlobalScale = 2.0f;
}
DroneSwarm::~DroneSwarm() {
}

void DroneSwarm::InitializeGraphics(Shader shader, float droneSpacing, float droneRadius, int slices) {
    spacing = droneSpacing;
    radius = droneRadius;

    // Load texture
    droneTexture = LoadTexture("resources/drone1.png");

    // Create mesh (GenMeshSphere provides the UV coordinates we need)
    droneMesh = GenMeshSphere(radius, slices, slices);

    // Create material
    droneMaterial = LoadMaterialDefault();  // default material
    droneMaterial.shader = shader;  // default shader

    // Bind the texture to the diffuse (albedo) map
    // texture0 is default but is actually named albedoMap on lighting.fs
    // base color in PBR (Physically Based Rendering), representing surface color without lighting or reflections.
    droneMaterial.maps[MATERIAL_MAP_DIFFUSE].texture = droneTexture;
    // Tint pass: WHITE = no darkening, texture shows at full brightness
    droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    // IMPORTANT: Raylib's lighting.fs uses 'albedoMap' to sample textures; albedoMap means base color
    droneMaterial.shader.locs[SHADER_LOC_MAP_DIFFUSE] =
        GetShaderLocation(droneMaterial.shader, "texture0");
}

void DroneSwarm::CreateDrones(int rows, int cols) {
    drones.clear();
    totalDroneRow = rows;
    totalDroneColumn = cols;
    totalDrones = rows * cols;

    // Center the grid on the origin: shift by half the total extent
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

// ================= Matrix Math & Targets =================
void DroneSwarm::UpdateMatrixTargets(float dt) {
    if (!isSwarmActive) return;

    // We use scrollX as a timer to trigger discrete, character-by-character steps
    scrollX += scrollSpeed * dt;
    int globalCharStep = (int)(scrollX * 0.15f); // Adjust 0.15f to change scroll speed

    Matrix transform = GetDisplayTransform();
    int currentDroneIdx = 0; // Represents our available pool of drones

    // 1. Group users dynamically onto the available lines
    std::vector<std::vector<std::pair<char, Color>>> physicalLines(guiLines);
    std::vector<bool> lineIsTyping(guiLines, false);

    for (int u = 0; u < guiUsers && u < users.size(); u++) {
        int targetLine = u % guiLines; // Modulus groups users onto however many lines exist

        // Add spacing between different users sharing the same line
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

    // 2. Iterate through each line and assign drones strictly to lit pixels
    for (int l = 0; l < guiLines; l++) {
        if (physicalLines[l].empty()) continue;

        int textLen = physicalLines[l].size();

        // FIX: Safe modulo math to prevent negative indices when scrollX is negative
        int startIdx = ((globalCharStep % textLen) + textLen) % textLen;

        // If typing, override the marquee.
        // Calculate approximately how many characters can fit on this line
        // (assuming ~13 drones per char) and lock the view to the right side.
        if (lineIsTyping[l]) {
            int dronesForThisLine = guiDrones / guiLines;
            int maxVisibleChars = dronesForThisLine / 13;
            if (maxVisibleChars < 1) maxVisibleChars = 1;

            startIdx = textLen - maxVisibleChars;
            if (startIdx < 0) startIdx = 0;
        }

        float cursorX = 0.0f;
        float startY = (guiLines - 1 - l) * 9.0f * spacing; // 9 units vertical spacing per line

        // 3. Map characters to drones until we run out of drones
        for (int i = 0; i < textLen; i++) {
            int cIdx = (startIdx + i) % textLen;

            // If typing, don't wrap the text in a loop. Stop at the end of the string.
            if (lineIsTyping[l] && (startIdx + i) >= textLen) break;

            char c = physicalLines[l][cIdx].first;
            Color cColor = physicalLines[l][cIdx].second;
            int charW = charWidthMap.count(c) ? charWidthMap[c] : 4;

            auto pixelsIt = charPixelMap.find(c);
            if (pixelsIt != charPixelMap.end()) {
                for (const auto& pixel : pixelsIt->second) {

                    // ONLY assign a drone if the pixel is ON
                    if (pixel.droneOn) {

                        // If we exhausted the drone slider limit, halt all generation
                        if (currentDroneIdx >= guiDrones) goto POOL_EXHAUSTED;

                        float localX = cursorX + (pixel.colIndex * spacing);
                        float localY = startY + ((7 - pixel.rowIndex) * spacing);
                        Vector3 localPos = { localX, localY, 0.0f };

                        Vector3 worldTarget = Vector3Transform(localPos, transform);
                        drones[currentDroneIdx].SetTargetPosition(worldTarget);

                        // Prevent crossing-lines from blinking as drones scramble to new letters
                        float dist = Vector3Distance(drones[currentDroneIdx].GetPosition(), worldTarget);
                        if (dist > 1.5f) {
                            drones[currentDroneIdx].displayColor = { 15, 15, 15, 255 }; // Dark during transit
                        } else {
                            drones[currentDroneIdx].displayColor = cColor; // Light up when slotted
                        }

                        currentDroneIdx++;
                    }
                }
            }

            cursorX += (charW + 1) * spacing; // Shift X cursor for the next character
        }
    }

POOL_EXHAUSTED:
    // 4. Ground any leftover drones in the pool that aren't needed for lit pixels
    for (int i = currentDroneIdx; i < drones.size(); i++) {
        Vector3 home = drones[i].GetHomePosition();
        drones[i].SetTargetPosition({home.x, home.y, home.z});
        drones[i].displayColor = { 15, 15, 15, 255 };
    }
}

// 3. CALL IT IN ANIMATE DRONES
void DroneSwarm::AnimateDrones() {
    float frameTime = GetFrameTime();
    UpdateMatrixTargets(frameTime); // <- Added here
    for (auto& drone : drones) {
        drone.Update(isSwarmActive, frameTime);
    }
}

// 4. REPLACE DrawDrones() TO SUPPORT PER-DRONE COLORS EFFICIENTLY
void DroneSwarm::DrawDrones() {
    // Group transforms by their packed color to minimize draw calls
    std::unordered_map<unsigned int, std::vector<Matrix>> colorBatches;

    for (int i = 0; i < drones.size(); i++) {
        if (i >= guiDrones && isSwarmActive) continue; // Hide unused pool

        Matrix scale = MatrixScale(lightSpread, lightSpread, lightSpread);
        Vector3 pos = drones[i].GetPosition();
        Matrix trans = MatrixTranslate(pos.x, pos.y, pos.z);
        Matrix finalTransform = MatrixMultiply(scale, trans);

        Color c = isSwarmActive ? drones[i].displayColor : BLACK;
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

// 5. IMPLEMENT IMGUI DRAWING
void DroneSwarm::DrawGUI() {
    ImGui::Begin("Dot-Matrix Settings");

    if (ImGui::SliderInt("Total Drones", &guiDrones, 10, totalDrones)) { }
    ImGui::SliderInt("Number of Lines", &guiLines, 1, 5);
    ImGui::SliderInt("Number of Users", &guiUsers, 1, 5);

    int calcWidth = guiDrones / (guiLines * 8);
    if (calcWidth < 1) calcWidth = 1;
    ImGui::Text("Calculated Grid Width: %d slots", calcWidth);

    ImGui::Separator();

    // NEW: Select which user receives keyboard input
    ImGui::Text("Active Typing User:");
    for (int i = 0; i < guiUsers; i++) {
        if (i > 0) ImGui::SameLine();
        ImGui::RadioButton(TextFormat("U%d", i + 1), &activeUserTyping, i);
    }

    if (ImGui::Button("Clear Active User Text")) {
        if (activeUserTyping < users.size()) {
            users[activeUserTyping].message = "";
        }
    }

    ImGui::Separator();

    for (int i = 0; i < guiUsers; i++) {
        ImGui::PushID(i);
        ImGui::Text("User %d Color", i + 1);

        float color[3] = { users[i].color.r/255.0f, users[i].color.g/255.0f, users[i].color.b/255.0f };
        if (ImGui::ColorEdit3("##color", color)) { // ## hides the label so it fits nicely
            users[i].color.r = (unsigned char)(color[0] * 255.0f);
            users[i].color.g = (unsigned char)(color[1] * 255.0f);
            users[i].color.b = (unsigned char)(color[2] * 255.0f);
        }
        ImGui::PopID();
    }

    ImGui::Separator();
    ImGui::SliderFloat("Scroll Speed", &scrollSpeed, 0.0f, 40.0f);
    if (ImGui::Button("Reset Scroll")) scrollX = -calcWidth;

    ImGui::End();
}


void DroneSwarm::DrawDisplayGrid() {
    if (!displayToggle) {
        Matrix transform = GetDisplayTransform();
        gridHeight = 7 * displayMaxLines;    // displayMaxLines adjusts height aka no. of lines to display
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

// ================= Input Mutations =================
bool DroneSwarm::IsSwarmActive() { return isSwarmActive; }

void DroneSwarm::ToggleSwarmActive() {
    isSwarmActive = !isSwarmActive;
    // Target assignment is now handled continuously in AnimateDrones()
}

void DroneSwarm::ResetGround() {
    scrollX = -10.0f; // Just reset the scroll position
}

void DroneSwarm::ResetDisplay() {
    displayOffset = {-26,20,-30};
    displayRotation = {40 * DEG2RAD,0,0};
}

void DroneSwarm::RandomizeColor() {
    // Obsolete: We handle colors per-user via ImGui now.
}

void DroneSwarm::AddDisplayOffset(Vector3 delta) {
    displayOffset = Vector3Add(displayOffset, delta);
}

void DroneSwarm::AddDisplayRotation(Vector3 delta) {
    displayRotation = Vector3Add(displayRotation, delta);
}

// These are now handled dynamically by the ImGui sliders,
// so the keyboard shortcuts can just be empty or directly map to the gui variables.
void DroneSwarm::AdjustGridWidth(int delta) { }
void DroneSwarm::AdjustGridLines(int delta) { }
void DroneSwarm::AdjustDroneCount(int rowDelta) { }

void DroneSwarm::AdjustLightSpread(float delta) {
    lightSpread += delta;
    if (lightSpread < 0.1f) lightSpread = 0.1f;
}

// ================= Live Typing Logic =================

void DroneSwarm::ProcessTyping(int key) {
    displayText += (char)toupper(key);
}

void DroneSwarm::ProcessBackspace() {
    if (!displayText.empty()) {
        displayText.pop_back();
    }
}

void DroneSwarm::ProcessEnter() {
    // Only save the most recently sent message, discard history
    if (!displayText.empty()) {
        if (activeUserTyping < users.size()) {
            users[activeUserTyping].message = displayText;
        }
        displayText = ""; // Clear live buffer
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
    const int kSpaceWidth = 4;  // a default width if unfamiliar character appears

    auto wrapString = [&](const std::string& str) {
        // FIX: If the string is completely empty, force a blank line.
        // This ensures pressing 'Enter' visually creates a new line.
        if (str.empty()) {
            wrappedLines.push_back(""); // if input string is empty then make an emptyline
            return;
        }

        std::stringstream ss(str);  // read the input string
        std::string word;   // a single word
        std::string currentLine = "";   // current line default empty
        int currentLineWidth = 0;   // width of line default empty
        // inputs the whole string to stringstream ss
        while (ss >> word) {
            int wordWidth = 0;  // current word width default 0

            for (char c : word) wordWidth += charWidthMap.count(c) ? charWidthMap[c] : kSpaceWidth;

            // Rule 3: Word is longer than the entire grid. Force split.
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

            // Rule 2: Word fits on a blank line, but not the current line. Next line.
            if (currentLineWidth + wordWidth > displayMaxWidth && !currentLine.empty()) {
                wrappedLines.push_back(currentLine);
                currentLine = word + " ";
                currentLineWidth = wordWidth + kSpaceWidth;
            } else {
                // Rule 1: Word fits on current line.
                currentLine += word + " ";
                currentLineWidth += wordWidth + kSpaceWidth;
            }
        }
        if (!currentLine.empty()) wrappedLines.push_back(currentLine);
    };

    // Safely apply scroll offset to history
    int startIdx = std::max(0, (int)rawTextHistory.size() - displayMaxLines - scrollIndex);
    int endIdx = std::max(0, (int)rawTextHistory.size() - scrollIndex);

    for (int i = startIdx; i < endIdx; i++) {
        wrapString(rawTextHistory[i]);
    }

    // FIX: Always reserve a dedicated line for the live typing buffer, even if empty
    wrapString(displayText);

    // Trim excess lines from the top to ensure it fits the strict canvas
    while (wrappedLines.size() > displayMaxLines) {
        wrappedLines.erase(wrappedLines.begin());
    }

    return wrappedLines;
}

void DroneSwarm::ScrollUp() {
    if (rawTextHistory.empty()) return;

    scrollIndex++;

    // Cap the scroll index so the oldest message never leaves the screen
    int maxScroll = (int)rawTextHistory.size() - 1;
    if (scrollIndex > maxScroll) {
        scrollIndex = maxScroll;
    }
}

void DroneSwarm::ScrollDown() {
    scrollIndex--;
    if (scrollIndex < 0) scrollIndex = 0;
}

void DroneSwarm::AdjustDisplayWidth(int amount) {
    // Obsolete: Width is now handled dynamically by ImGui (guiDrones / 13 * 5)
}

void DroneSwarm::AdjustDisplayLines(int amount) {
    // Obsolete: Lines are now handled by ImGui (guiLines)
}