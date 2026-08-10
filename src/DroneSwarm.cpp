#include "DroneSwarm.h"
#include "raymath.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <iostream>

// Extra vertical gap (in units of `spacing`) inserted between two stacked
// display lines. Every line gets this gap above it EXCEPT the bottom-most
// ("last") line in the wrapped-lines list, which sits flush with no line
// below it to separate from.
static constexpr float kLineGapSpacing = 2.0f;

namespace {

std::string UppercaseAscii(std::string text) {
    for (char& character : text) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return text;
}

bool HasVisibleText(const std::string& text) {
    return std::any_of(text.begin(), text.end(), [](const unsigned char character) {
        return !std::isspace(character);
    });
}

} // namespace

DroneSwarm::DroneSwarm(int gridGroundSize, float gridSpacing):
    totalDrones(100), totalDroneRow(10), totalDroneColumn(10),
    activeDroneLimit(0), activeDroneCount(0), isSwarmActive(false),
    lightSpread(.5f),
    droneColor(DARKGRAY), droneDisplayColor(WHITE),
    spacing(1.5f), radius(0.25f), gridLines(4), gridWidth(35), gridHeight(3),
    displayOffset({-26,20,-30}),
    displayRotation({40.0f * DEG2RAD, 0.0f, 0.0f}),
    proximitySafetyFactor(0.5f), minPairwiseDistance(-1.0f)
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
    const int kDefaultCharWidth = 2;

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

void DroneSwarm::AnimateDrones() {
    float frameTime = GetFrameTime();
    for (auto& drone : drones) {
        drone.Update(isSwarmActive, frameTime);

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

void DroneSwarm::UpsertUser(message_ticker::UserProfile user) {
    const auto existing = std::find_if(users.begin(), users.end(), [id = user.id](const auto& candidate) {
        return candidate.id == id;
    });

    if (existing == users.end()) {
        users.push_back(std::move(user));
        ++userPresentationRevision;
        return;
    }
    if (*existing != user) {
        *existing = std::move(user);
        ++userPresentationRevision;
    }
}

message_ticker::MessageId DroneSwarm::AppendMessage(
    const message_ticker::UserId authorId,
    std::string text,
    const std::int64_t sentAtUnixMilliseconds) {
    if (!HasVisibleText(text)) {
        return 0;
    }

    const message_ticker::MessageId id = nextMessageId++;
    messages.push_back({id, authorId, std::move(text), sentAtUnixMilliseconds, nextMessageSequence++});
    ++messageRevision;
    displayText.clear();
    scrollIndex = 0;
    AssignDroneTargets();
    return id;
}

bool DroneSwarm::UpdateMessageText(const message_ticker::MessageId id, std::string text) {
    if (!HasVisibleText(text)) {
        return false;
    }

    const auto message = std::find_if(messages.begin(), messages.end(), [id](const auto& candidate) {
        return candidate.id == id;
    });
    if (message == messages.end() || message->text == text) {
        return false;
    }

    message->text = std::move(text);
    ++messageRevision;
    AssignDroneTargets();
    return true;
}

bool DroneSwarm::DeleteMessage(const message_ticker::MessageId id) {
    const auto message = std::find_if(messages.begin(), messages.end(), [id](const auto& candidate) {
        return candidate.id == id;
    });
    if (message == messages.end()) {
        return false;
    }

    messages.erase(message);
    ++messageRevision;
    const int maxScroll = std::max(0, static_cast<int>(messages.size()) - 1);
    scrollIndex = std::min(scrollIndex, maxScroll);
    AssignDroneTargets();
    return true;
}

void DroneSwarm::SetLiveDraft(std::string text) {
    text = UppercaseAscii(std::move(text));
    if (displayText == text) {
        return;
    }
    displayText = std::move(text);
    scrollIndex = 0;
    AssignDroneTargets();
}

// Legacy Raylib keyboard entry points remain thin adapters over the same
// draft/message source. The ImGui composer is the active UI path.
void DroneSwarm::ProcessTyping(const int key) {
    if (key < 32 || key > 125) {
        return;
    }
    std::string updatedDraft = displayText;
    updatedDraft.push_back(static_cast<char>(key));
    SetLiveDraft(std::move(updatedDraft));
}

void DroneSwarm::ProcessBackspace() {
    if (displayText.empty()) {
        return;
    }
    std::string updatedDraft = displayText;
    updatedDraft.pop_back();
    SetLiveDraft(std::move(updatedDraft));
}

void DroneSwarm::ProcessEnter() {
    const message_ticker::UserId authorId = users.empty() ? 0 : users.front().id;
    AppendMessage(authorId, displayText, static_cast<std::int64_t>(GetTime() * 1000.0));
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

    // The 3D history is derived from the one structured message store.
    int startIdx = std::max(0, (int)messages.size() - displayMaxLines - scrollIndex);
    int endIdx = std::max(0, (int)messages.size() - scrollIndex);

    for (int i = startIdx; i < endIdx; i++) {
        // The drone font is uppercase; preserve the original message text in
        // the source store and only transform this derived display view.
        wrapString(UppercaseAscii(messages[i].text));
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
    if (messages.empty()) return;

    scrollIndex++;

    // Cap the scroll index so the oldest message never leaves the screen
    int maxScroll = (int)messages.size() - 1;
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
