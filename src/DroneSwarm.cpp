#include "DroneSwarm.h"
#include "raymath.h"
#include <fstream>
#include <sstream>
#include <iostream>

DroneSwarm::DroneSwarm(int gridGroundSize, float gridSpacing):
    totalDrones(100), totalDroneRow(10), totalDroneColumn(10),
    activeDroneLimit(0), activeDroneCount(0), isSwarmActive(false),
    lightSpread(.5f),
    droneColor(BLACK), droneDisplayColor(WHITE),
    spacing(1.5f), radius(0.25f), gridLines(4), gridWidth(35), gridHeight(4),
    displayOffset({-26,20,-30}),
    displayRotation({40.0f * DEG2RAD, 0.0f, 0.0f}) {
    users.push_back({ GREEN, "HELLO WORLD" });
    users.push_back({ RED, "" });
    users.push_back({ BLUE, "" });
    users.push_back({ YELLOW, "" });
    users.push_back({ PURPLE, "" });
    // Initialize normally
    rlImGuiSetup(true);

    // Scale all fonts globally to 1.5x their original size
    // This can be changed dynamically inside your game loop
    ImGui::GetIO().FontGlobalScale = 2.0f; }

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

// 2. REPLACE AssignDroneTargets() WITH THIS CONTINUOUS UPDATE FUNCTION
void DroneSwarm::UpdateMatrixTargets(float dt) {
    if (!isSwarmActive) return;

    scrollX += scrollSpeed * dt;

    int totalRows = guiLines * 8;
    int calcWidth = guiDrones / totalRows;
    if (calcWidth < 1) calcWidth = 1;

    // --- FIX 2: Marquee Auto-Wrap ---
    // Find the longest message on the board
    int maxTextWidth = 0;
    for (int u = 0; u < guiUsers && u < users.size(); u++) {
        int currentWidth = 0;
        for (char c : users[u].message) {
            currentWidth += charWidthMap.count(c) ? charWidthMap[c] : 4;
        }
        if (currentWidth > maxTextWidth) maxTextWidth = currentWidth;
    }

    // If the text has scrolled completely off the left side of the board,
    // reset it to the right side so it loops!
    if (scrollX > maxTextWidth + 5) {
        scrollX = -calcWidth;
    }
    // --------------------------------

    Matrix transform = GetDisplayTransform();

    for (int i = 0; i < drones.size(); i++) {
        if (i >= guiDrones) {
            Vector3 home = drones[i].GetHomePosition();
            drones[i].SetTargetPosition({home.x, home.y, home.z});
            drones[i].displayColor = { 15, 15, 15, 255 };
            continue;
        }

        int row = i / calcWidth;
        int col = i % calcWidth;

        if (row >= totalRows) {
            Vector3 home = drones[i].GetHomePosition();
            drones[i].SetTargetPosition({home.x, home.y, home.z});
            drones[i].displayColor = { 15, 15, 15, 255 };
            continue;
        }

        int lineIdx = row / 8;
        int pixelRow = row % 8;

        Color targetColor = { 25, 25, 25, 255 };
        float zOffset = 0.0f;

        if (lineIdx < guiUsers && lineIdx < users.size() && pixelRow < 7) {
            std::string text = users[lineIdx].message;
            int absolutePixelX = col + (int)scrollX;

            int cursorX = 0;
            for (char c : text) {
                int charW = charWidthMap.count(c) ? charWidthMap[c] : 4;

                if (absolutePixelX >= cursorX && absolutePixelX < cursorX + charW) {
                    int localCol = absolutePixelX - cursorX;
                    auto pixelsIt = charPixelMap.find(c);

                    if (pixelsIt != charPixelMap.end()) {
                        for (const auto& pixel : pixelsIt->second) {
                            if (pixel.colIndex == localCol && pixel.rowIndex == pixelRow && pixel.droneOn) {
                                targetColor = users[lineIdx].color;
                                zOffset = radius * 3.0f;
                                break;
                            }
                        }
                    }
                }
                cursorX += charW;
                if (cursorX > absolutePixelX) break;
            }
        }

        float localX = col * spacing;
        float localY = (totalRows - row) * spacing;
        Vector3 localPos = { localX, localY, zOffset };

        Vector3 worldTarget = Vector3Transform(localPos, transform);
        drones[i].SetTargetPosition(worldTarget);

        // --- FIX 1: Prevent Liftoff Blinking ---
        // If the drone is more than 1 unit away from its target slot in the sky,
        // force it to stay dark. It will only light up when it clicks into place.
        float dist = Vector3Distance(drones[i].GetPosition(), worldTarget);
        if (dist > 1.0f) {
            drones[i].displayColor = { 15, 15, 15, 255 };
        } else {
            drones[i].displayColor = targetColor;
        }
        // ---------------------------------------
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

// 6. UPDATE TYPING FUNCTIONS TO FEED USER 0's MESSAGE
// This concatenates the raw text history seamlessly, fixing the old scrolling bug
void DroneSwarm::ProcessTyping(int key) {
    if (activeUserTyping < users.size()) {
        users[activeUserTyping].message += (char)toupper(key);

        // Auto-scroll to the end of the text so you can see what you are typing
        int w = 0;
        for (char c : users[activeUserTyping].message) {
            w += charWidthMap.count(c) ? charWidthMap[c] : 4;
        }

        int totalRows = guiLines * 8;
        int calcWidth = guiDrones / totalRows;
        if (calcWidth < 1) calcWidth = 1;

        if (w > calcWidth) {
            scrollX = w - calcWidth + 5; // Snap the view to the end of your word
        }
    }
}

void DroneSwarm::ProcessBackspace() {
    if (activeUserTyping < users.size() && !users[activeUserTyping].message.empty()) {
        users[activeUserTyping].message.pop_back();
    }
}

void DroneSwarm::ProcessEnter() {
    if (activeUserTyping < users.size()) {
        // Instead of clearing the line, let's just add a visible space separator
        users[activeUserTyping].message += "   ";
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