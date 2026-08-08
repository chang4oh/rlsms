#include "DroneSwarm.h"
#include "raymath.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <algorithm>

// Extra vertical gap (in units of `spacing`) inserted between two stacked
// display lines. Every line gets this gap above it EXCEPT the bottom-most
// ("last") line in the wrapped-lines list, which sits flush with no line
// below it to separate from.
static constexpr float kLineGapSpacing = 2.0f;

DroneSwarm::DroneSwarm(int gridGroundSize, float gridSpacing):
    totalDrones(100), totalDroneRow(10), totalDroneColumn(10),
    activeDroneLimit(0), activeDroneCount(0), isSwarmActive(false),
    lightSpread(.5f),
    droneColor(DARKGRAY), droneDisplayColor(WHITE),
    spacing(1.5f), radius(0.25f), gridLines(4), gridWidth(35), gridHeight(3),
    displayOffset({-26,20,-30}),
    displayRotation({40.0f * DEG2RAD, 0.0f, 0.0f}),
    proximitySafetyFactor(0.5f), minPairwiseDistance(-1.0f),
    scrollModeActive(false), scrollCharIndex(0), scrollTimer(0.0f),
    scrollTickInterval(0.6f), scrollSlotCount(0)
{}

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

void DroneSwarm::AssignDroneTargets() {
    activeDroneCount = 0;
    const int kDefaultCharWidth = 4;

    Matrix transform = GetDisplayTransform();
    std::vector<std::string> displayLines = GetWrappedDisplayLines();

    bool outOfDrones = false;
    int characterCounter = 0; // Unique ID for each character instance

    // Reset all character IDs initially
    for (auto& drone : drones) {
        drone.SetCharID(-1);
    }

    // 1. ASSIGN TEXT DRONES (LOOPING FROM BOTTOM TO TOP)
    for (int i = (int)displayLines.size() - 1; i >= 0; i--) {
        if (outOfDrones) break;

        std::string textStr = displayLines[i];
        int currentColumnOffset = 0;
        int rowFromBottom = (int)displayLines.size() - 1 - i;
        // Base per-line height, plus one kLineGapSpacing gap for every line
        // below this one. The bottom/last line has rowFromBottom == 0, so it
        // naturally gets no added gap.
        float localY = rowFromBottom * (7 * spacing) + rowFromBottom * (kLineGapSpacing * spacing);

        for (char c : textStr) {
            auto pixelsIt = charPixelMap.find(c);

            // Count drones needed for this character
            int neededDrones = 0;
            if (pixelsIt != charPixelMap.end()) {
                for (const auto& pixel : pixelsIt->second) {
                    if (pixel.droneOn) neededDrones++;
                }
            }

            // Check if we have enough drones left for the entire character
            if (activeDroneCount + neededDrones > totalDrones) {
                outOfDrones = true;
                break; // Stop to prevent partial characters
            }

            int currentCharID = characterCounter++;

            // Assign targets and set charID
            if (pixelsIt != charPixelMap.end()) {
                for (const auto& pixel : pixelsIt->second) {
                    if (pixel.droneOn) {
                        float invertedRow = 7 - pixel.rowIndex;
                        float localX = (spacing / 2.0f) + (spacing * (currentColumnOffset + pixel.colIndex));
                        float finalLocalY = localY + ((spacing * invertedRow) - (spacing / 2.0f));

                        Vector3 localPos = { localX, finalLocalY, 0.0f };

                        if (isSwarmActive) {
                            drones[activeDroneCount].SetTargetPosition(Vector3Transform(localPos, transform));
                        } else {
                            Vector3 home = drones[activeDroneCount].GetHomePosition();
                            drones[activeDroneCount].SetTargetPosition({home.x, home.y, home.z});
                        }

                        // Associate this drone with the current character instance
                        drones[activeDroneCount].SetCharID(currentCharID);

                        activeDroneCount++;
                    }
                }
            }
            auto widthIt = charWidthMap.find(c);
            currentColumnOffset += (widthIt != charWidthMap.end()) ? widthIt->second : kDefaultCharWidth;
        }
    }

    // 2. ASSIGN UNUSED DRONES
    for (int i = activeDroneCount; i < totalDrones; i++) {
        drones[i].SetCharID(-1);
        if (isSwarmActive) {
            int holdingCols = 30;
            float localX = (i % holdingCols) * spacing;
            float localY = (i / holdingCols) * spacing;
            float localZ = -15.0f * spacing;
            Vector3 localPos = { localX, localY, localZ };
            drones[i].SetTargetPosition(Vector3Transform(localPos, transform));
        } else {
            Vector3 home = drones[i].GetHomePosition();
            drones[i].SetTargetPosition({home.x, home.y, home.z});
        }
    }
}

void DroneSwarm::ToggleScrollMode() {
    scrollModeActive = !scrollModeActive;
    scrollCharIndex = 0;
    scrollTimer = 0.0f;
    if (scrollModeActive) {
        AssignScrollTargets();
    } else {
        AssignDroneTargets(); // hand control back to the normal chat/wrap display
    }
}

void DroneSwarm::SetScrollText(const std::string& text) {
    scrollText = text;
    scrollCharIndex = 0;
    scrollTimer = 0.0f;
    if (scrollModeActive) AssignScrollTargets();
}

int DroneSwarm::GetMaxPixelsPerChar() const {
    int maxCount = 0;
    for (const auto& entry : charPixelMap) {
        int count = 0;
        for (const auto& pixel : entry.second) {
            if (pixel.droneOn) count++;
        }
        maxCount = std::max(maxCount, count);
    }
    return maxCount;
}

int DroneSwarm::GetMaxCharWidth() const {
    int maxWidth = 0;
    for (const auto& entry : charWidthMap) {
        maxWidth = std::max(maxWidth, entry.second);
    }
    return maxWidth;
}

// Fixed-slot scrolling ticker. The display is divided into `scrollSlotCount`
// character-sized slots, each permanently reserved to the same block of
// `dronesPerSlot` drones (sized for the "busiest" character in the font).
// Every tick, each slot just looks up whichever character now falls in its
// position and re-forms its OWN reserved drones into that character's
// on-pixels - unused drones in the block are tucked into a small packed
// grid behind the display. Because a slot's drones never leave that slot's
// local footprint, a scroll tick can't create the long cross-display flights
// that would be the main collision risk - each character stays "in place of"
// its own slot the whole time.
void DroneSwarm::AssignScrollTargets() {
    Matrix transform = GetDisplayTransform();

    for (auto& drone : drones) drone.SetCharID(-1);

    if (!isSwarmActive) {
        // Grounded: same convention as the normal display path - everyone goes home.
        for (auto& drone : drones) {
            Vector3 home = drone.GetHomePosition();
            drone.SetTargetPosition({ home.x, home.y, home.z });
        }
        activeDroneCount = 0;
        scrollSlotCount = 0;
        return;
    }

    int maxPixelsPerChar = GetMaxPixelsPerChar();
    int cellWidth = GetMaxCharWidth();

    if (scrollText.empty() || maxPixelsPerChar <= 0 || cellWidth <= 0) {
        activeDroneCount = 0;
        scrollSlotCount = 0;
        return;
    }

    int numSlots = std::min(displayMaxWidth / cellWidth, totalDrones / maxPixelsPerChar);
    numSlots = std::max(numSlots, 1);
    scrollSlotCount = numSlots;

    int dronesPerSlot = maxPixelsPerChar;
    int textLen = (int)scrollText.size();
    const int kIdleCols = 5; // packing width for a slot's unused/idle drones

    for (int slot = 0; slot < numSlots; slot++) {
        int reservedStart = slot * dronesPerSlot;
        float slotBaseX = slot * cellWidth * spacing;

        int idx = ((scrollCharIndex + slot) % textLen + textLen) % textLen;
        char c = scrollText[idx];
        auto pixelsIt = charPixelMap.find(c);

        int usedInSlot = 0;
        if (pixelsIt != charPixelMap.end()) {
            for (const auto& pixel : pixelsIt->second) {
                if (!pixel.droneOn) continue;

                int droneIdx = reservedStart + usedInSlot;
                if (droneIdx >= totalDrones) break;

                float invertedRow = 7 - pixel.rowIndex;
                float localX = slotBaseX + (spacing / 2.0f) + (spacing * pixel.colIndex);
                float localY = (spacing * invertedRow) - (spacing / 2.0f);
                Vector3 localPos = { localX, localY, 0.0f };

                drones[droneIdx].SetTargetPosition(Vector3Transform(localPos, transform));
                drones[droneIdx].SetCharID(slot);
                usedInSlot++;
            }
        }

        // Park this slot's remaining reserved drones in a small packed grid
        // behind the display, still local to the slot's own X range - each
        // one exactly `spacing` apart so they never trip the proximity check
        // against each other.
        for (int j = usedInSlot; j < dronesPerSlot; j++) {
            int droneIdx = reservedStart + j;
            if (droneIdx >= totalDrones) break;

            int idleCol = j % kIdleCols;
            int idleRow = j / kIdleCols;
            float parkX = slotBaseX + idleCol * spacing;
            float parkY = -3.0f * spacing - idleRow * spacing;
            float parkZ = -3.0f * spacing;
            Vector3 localPos = { parkX, parkY, parkZ };

            drones[droneIdx].SetTargetPosition(Vector3Transform(localPos, transform));
            drones[droneIdx].SetCharID(-1);
        }
    }

    activeDroneCount = std::min(numSlots * dronesPerSlot, totalDrones);

    // Any drones beyond the reserved scroll block use the same holding
    // pattern as the normal (non-scrolling) display path.
    for (int i = activeDroneCount; i < totalDrones; i++) {
        int holdingCols = 30;
        float localX = (i % holdingCols) * spacing;
        float localY = (i / holdingCols) * spacing;
        float localZ = -15.0f * spacing;
        Vector3 localPos = { localX, localY, localZ };
        drones[i].SetTargetPosition(Vector3Transform(localPos, transform));
        drones[i].SetCharID(-1);
    }
}


void DroneSwarm::AnimateDrones() {
    float frameTime = GetFrameTime();
    for (auto& drone : drones) {
        drone.Update(isSwarmActive, frameTime);

    }

    if (scrollModeActive && !scrollText.empty()) {
        scrollTimer += frameTime;
        if (scrollTimer >= scrollTickInterval) {
            scrollTimer -= scrollTickInterval;
            scrollCharIndex++;
            AssignScrollTargets();
        }
    }

    ValidateSwarm();
}

// Skybrush-style real-time proximity check: scans every pair of drones that
// are actually part of the airborne display formation and flags any pair
// closer together than the safety threshold. Ground/holding drones are
// deliberately packed close (like a takeoff grid) and are excluded, the same
// way Skybrush restricts proximity warnings to drones above the minimum
// navigation altitude so a dense takeoff grid doesn't spam false positives.
void DroneSwarm::ValidateSwarm() {
    proximityViolations.clear();
    minPairwiseDistance = -1.0f; // -1 signals "nothing was checked"

    if (!isSwarmActive || activeDroneCount < 2) return;

    // Threshold is derived from `spacing` rather than hard-coded, so it
    // automatically tracks whatever spacing the swarm is currently using.
    // Half of `spacing` allows two lit pixels of the same character (which
    // are legitimately exactly `spacing` apart) to pass, while still
    // catching drones that end up effectively coincident.
    float safetyDistance = spacing * proximitySafetyFactor;

    for (int a = 0; a < activeDroneCount; a++) {
        Vector3 posA = drones[a].GetPosition();
        for (int b = a + 1; b < activeDroneCount; b++) {
            float dist = Vector3Distance(posA, drones[b].GetPosition());

            if (minPairwiseDistance < 0.0f || dist < minPairwiseDistance) {
                minPairwiseDistance = dist;
            }

            if (dist < safetyDistance) {
                proximityViolations.push_back({ a, b, dist });
            }
        }
    }
}

void DroneSwarm::DrawDrones() {
    std::vector<Matrix> displayTransforms;
    std::vector<Matrix> groundTransforms;

    displayTransforms.reserve(activeDroneCount);
    groundTransforms.reserve(drones.size() - activeDroneCount);

    const float seatedThreshold = 0.2f;

    // Track which character IDs are 100% seated
    std::unordered_map<int, bool> charIsSeated;

    if (isSwarmActive) {
        // Step A: Assume all active character IDs are fully seated
        for (int i = 0; i < activeDroneCount; i++) {
            int id = drones[i].GetCharID();
            if (id != -1 && charIsSeated.find(id) == charIsSeated.end()) {
                charIsSeated[id] = true;
            }
        }

        // Step B: If ANY drone in a character is NOT seated, mark that charID false
        for (int i = 0; i < activeDroneCount; i++) {
            int id = drones[i].GetCharID();
            if (id != -1) {
                Vector3 pos = drones[i].GetPosition();
                Vector3 targetPos = drones[i].GetTargetPosition();
                if (Vector3Distance(pos, targetPos) > seatedThreshold) {
                    charIsSeated[id] = false;
                }
            }
        }
    }

    // Step C: Build transformation matrices
    for (int i = 0; i < drones.size(); i++) {
        Matrix scale = MatrixScale(lightSpread, lightSpread, lightSpread);
        Vector3 pos = drones[i].GetPosition();
        Matrix trans = MatrixTranslate(pos.x, pos.y, pos.z);
        Matrix finalTransform = MatrixMultiply(scale, trans);

        int id = drones[i].GetCharID();

        // Only draw in display color if swarm is active AND the whole character is seated
        if (i < activeDroneCount && isSwarmActive && id != -1 && charIsSeated[id] == true) {
            displayTransforms.push_back(finalTransform);
        } else {
            groundTransforms.push_back(finalTransform);
        }
    }

    // Render seated character display color
    if (!displayTransforms.empty()) {
        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = droneDisplayColor;
        DrawMeshInstanced(droneMesh, droneMaterial, displayTransforms.data(), (int)displayTransforms.size());
    }

    // Render moving/ground/unassigned base color
    if (!groundTransforms.empty()) {
        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = droneColor;
        DrawMeshInstanced(droneMesh, droneMaterial, groundTransforms.data(), (int)groundTransforms.size());
    }
}

void DroneSwarm::DrawDisplayGrid() {
    if (!displayToggle) {
        Matrix transform = GetDisplayTransform();
        // displayMaxLines adjusts height aka no. of lines to display.
        // Every line except the last (bottom-most) one carries an extra
        // kLineGapSpacing gap above it, so there are (displayMaxLines - 1)
        // gaps total to add on top of the base per-line height.
        int lineGaps = (displayMaxLines > 0) ? (displayMaxLines - 1) : 0;
        gridHeight = (int)(7 * displayMaxLines + kLineGapSpacing * lineGaps);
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
bool DroneSwarm::IsSwarmActive() {return isSwarmActive;}
void DroneSwarm::ToggleSwarmActive() { isSwarmActive = !isSwarmActive; AssignDroneTargets(); }
void DroneSwarm::ResetGround() { AssignDroneTargets(); }
void DroneSwarm::ResetDisplay() { displayOffset = {-26,20,-30}; displayRotation = {40 * DEG2RAD,0,0}; AssignDroneTargets(); }
void DroneSwarm::RandomizeColor() {
    droneDisplayColor = { (unsigned char)GetRandomValue(50, 255), (unsigned char)GetRandomValue(50, 255), (unsigned char)GetRandomValue(50, 255), 255 };
}


void DroneSwarm::AddDisplayOffset(Vector3 delta) { displayOffset = Vector3Add(displayOffset, delta); AssignDroneTargets(); }
void DroneSwarm::AddDisplayRotation(Vector3 delta) { displayRotation = Vector3Add(displayRotation, delta); AssignDroneTargets(); }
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
    if (scrollModeActive) {
        scrollText += (char)toupper(key);
        return;
    }
    displayText += (char)toupper(key);
    scrollIndex = 0; // Instantly scroll down to live view
    AssignDroneTargets();
}

void DroneSwarm::ProcessBackspace() {
    if (scrollModeActive) {
        if (!scrollText.empty()) scrollText.pop_back();
        return;
    }
    if (!displayText.empty()) {
        displayText.pop_back();
        scrollIndex = 0; // Instantly scroll down to live view
        AssignDroneTargets();
    }
}

void DroneSwarm::ProcessEnter() {
    if (scrollModeActive) {
        // Commit the typed text and (re)start the ticker from the beginning.
        scrollCharIndex = 0;
        scrollTimer = 0.0f;
        AssignScrollTargets();
        return;
    }
    if (!displayText.empty() && displayText.find_first_not_of(' ') != std::string::npos) {
        rawTextHistory.push_back(displayText);
        displayText = "";
        scrollIndex = 0; // Ensure sending a message also snaps to the bottom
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

    AssignDroneTargets();
}

void DroneSwarm::ScrollDown() {
    scrollIndex--;
    if (scrollIndex < 0) scrollIndex = 0;

    AssignDroneTargets(); // Force drones to physically move
}

void DroneSwarm::AdjustDisplayWidth(int amount) {
    displayMaxWidth += amount;
    if (displayMaxWidth < 10) displayMaxWidth = 10; // Prevent dividing by zero crash

    AssignDroneTargets();
}

void DroneSwarm::AdjustDisplayLines(int amount) {
    displayMaxLines += amount;
    if (displayMaxLines < 1) displayMaxLines = 1; // Prevent zero crash

    AssignDroneTargets();
}