#include "DroneSwarm.h"
#include "raymath.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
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

bool IsValidUserName(const std::string& name) {
    if (name.empty() || name.size() > 24 || !HasVisibleText(name)) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](const unsigned char character) {
        return character >= 32 && character <= 126;
    });
}

bool SameUserName(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index]))) {
            return false;
        }
    }
    return true;
}

char UppercaseAsciiCharacter(const char character) {
    if (character >= 'a' && character <= 'z') {
        return static_cast<char>(character - 'a' + 'A');
    }
    return character;
}

std::uint32_t PackColor(const Color color) {
    return static_cast<std::uint32_t>(color.r) |
           (static_cast<std::uint32_t>(color.g) << 8U) |
           (static_cast<std::uint32_t>(color.b) << 16U) |
           (static_cast<std::uint32_t>(color.a) << 24U);
}

Color UnpackColor(const std::uint32_t packed) {
    return {
        static_cast<unsigned char>(packed & 0xffU),
        static_cast<unsigned char>((packed >> 8U) & 0xffU),
        static_cast<unsigned char>((packed >> 16U) & 0xffU),
        static_cast<unsigned char>((packed >> 24U) & 0xffU),
    };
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
    rows = std::max(1, rows);
    cols = std::max(1, cols);
    drones.clear();
    totalDroneRow = rows;
    totalDroneColumn = cols;
    totalDrones = rows * cols;

    // Center the grid on the origin: shift by half the total extent
    float halfWidth  = (cols - 1) * spacing * 0.5f;
    float halfDepth  = (rows - 1) * spacing * 0.5f;

    for (int r = 0; r < rows; r++) {
        // A short stagger avoids a single take-off burst without adding the
        // multi-second delay that previously left the ticker waiting long
        // after its configured interval.
        float rowDelay = r * 0.02f;

        for (int c = 0; c < cols; c++) {
            float homeX = c * spacing - halfWidth;
            float homeY = 0.0f + radius;
            float homeZ = r * spacing - halfDepth;

            drones.emplace_back(Vector3{ homeX, homeY, homeZ }, rowDelay);
        }
    }
    RebuildDisplayPixelCells();
}

void DroneSwarm::SetDroneCount(int count) {
    count = std::max(1, count);
    const int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count)))));
    const int rows = std::max(1, static_cast<int>(std::ceil(static_cast<float>(count) / static_cast<float>(cols))));

    drones.clear();
    totalDroneRow = rows;
    totalDroneColumn = cols;
    totalDrones = count;

    const float halfWidth = (cols - 1) * spacing * 0.5f;
    const float halfDepth = (rows - 1) * spacing * 0.5f;
    for (int row = 0; row < rows && static_cast<int>(drones.size()) < count; ++row) {
        const float rowDelay = row * 0.02f;
        for (int col = 0; col < cols && static_cast<int>(drones.size()) < count; ++col) {
            const Vector3 home{
                col * spacing - halfWidth,
                radius,
                row * spacing - halfDepth,
            };
            drones.emplace_back(home, rowDelay);
        }
    }
    RebuildDisplayPixelCells();
    AssignDroneTargets();
}

Matrix DroneSwarm::GetDisplayTransform() const {
    Matrix rot = MatrixRotateXYZ(displayRotation);
    Matrix trans = MatrixTranslate(displayOffset.x, displayOffset.y, displayOffset.z);
    return MatrixMultiply(rot, trans);
}

void DroneSwarm::AssignDroneTargets() {
    const Matrix transform = GetDisplayTransform();
    if (tickerDrivesDisplay) {
        AssignTickerDroneTargets(transform);
        return;
    }
    AssignHistoryDroneTargets(transform);
}

void DroneSwarm::AssignHistoryDroneTargets(const Matrix& transform) {
    activeDroneCount = 0;
    const int kDefaultCharWidth = 2;

    const std::vector<DisplayLine> displayLines = GetHistoryDisplayLines();

    bool outOfDrones = false;
    int characterCounter = 0; // Unique ID for each character instance

    // Reset all character IDs initially
    for (auto& drone : drones) {
        drone.SetCharID(-1);
        drone.SetCharacterSlotId(-1);
        drone.SetDisplayCell(false);
        drone.SetDisplayVisible(false);
        drone.SetDisplayColor(droneColor);
    }

    // 1. ASSIGN TEXT DRONES (LOOPING FROM BOTTOM TO TOP)
    for (int i = (int)displayLines.size() - 1; i >= 0; i--) {
        if (outOfDrones) break;

        const DisplayLine& line = displayLines[i];
        int currentColumnOffset = 0;
        int rowFromBottom = (int)displayLines.size() - 1 - i;
        // Base per-line height, plus one kLineGapSpacing gap for every line
        // below this one. The bottom/last line has rowFromBottom == 0, so it
        // naturally gets no added gap.
        float localY = rowFromBottom * (fontRows * spacing) + rowFromBottom * (kLineGapSpacing * spacing);

        for (const DisplayGlyph& glyph : line) {
            const char c = glyph.character;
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
                        float invertedRow = static_cast<float>(fontRows - pixel.rowIndex);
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
                        drones[activeDroneCount].SetDisplayColor(glyph.color);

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

    std::vector<int> visibleDrones;
    visibleDrones.reserve(activeDroneCount);
    for (int index = 0; index < activeDroneCount; ++index) {
        if (drones[index].GetCharID() != -1) {
            visibleDrones.push_back(index);
        }
    }
    if (visibleDrones.size() < 2) {
        return;
    }

    for (std::size_t a = 0; a < visibleDrones.size(); ++a) {
        const int droneA = visibleDrones[a];
        Vector3 posA = drones[droneA].GetPosition();
        for (std::size_t b = a + 1; b < visibleDrones.size(); ++b) {
            const int droneB = visibleDrones[b];
            float dist = Vector3Distance(posA, drones[droneB].GetPosition());

            if (minPairwiseDistance < 0.0f || dist < minPairwiseDistance) {
                minPairwiseDistance = dist;
            }

            if (dist < safetyDistance) {
                proximityViolations.push_back({ droneA, droneB, dist });
            }
        }
    }
}

void DroneSwarm::DrawDrones() {
    std::unordered_map<std::uint32_t, std::vector<Matrix>> displayTransformsByColor;
    std::vector<Matrix> groundTransforms;

    groundTransforms.reserve(drones.size());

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

        // A hidden staged pixel is deliberately not rendered. It remains at
        // its permanent display coordinate so the next glyph can light it
        // immediately, without a dark drone filling every blank cell.
        if (i < activeDroneCount && isSwarmActive && id != -1 && charIsSeated[id] == true) {
            displayTransformsByColor[PackColor(drones[i].GetDisplayColor())].push_back(finalTransform);
        } else if (!isSwarmActive || !drones[i].IsDisplayCell()) {
            groundTransforms.push_back(finalTransform);
        }
    }

    // Render every completely seated character with the color carried by its
    // ticker reel cells. A character remains one batch/color so it cannot
    // visually split while its drones are still moving into position.
    for (const auto& [packedColor, transforms] : displayTransformsByColor) {
        if (transforms.empty()) {
            continue;
        }
        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = UnpackColor(packedColor);
        DrawMeshInstanced(droneMesh, droneMaterial, transforms.data(), static_cast<int>(transforms.size()));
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
        gridHeight = (int)(fontRows * displayMaxLines + kLineGapSpacing * lineGaps);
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
    SetDroneCount(totalDrones + rowDelta * std::max(1, totalDroneColumn));
}
void DroneSwarm::AdjustLightSpread(float delta) {
    lightSpread += delta;
    if (lightSpread < 0.1f) lightSpread = 0.1f;
}

void DroneSwarm::UpsertUser(message_ticker::UserProfile user) {
    if (user.id == 0 || !IsValidUserName(user.displayName)) {
        return;
    }
    nextUserId = std::max(nextUserId, user.id + 1);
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

message_ticker::UserId DroneSwarm::AddUser(
    std::string displayName,
    const message_ticker::Rgba8 color) {
    if (!IsValidUserName(displayName)) {
        return 0;
    }

    const auto sameName = std::find_if(users.begin(), users.end(), [&displayName](const message_ticker::UserProfile& user) {
        return SameUserName(user.displayName, displayName);
    });
    if (sameName != users.end()) {
        if (sameName->active) {
            return 0;
        }
        sameName->active = true;
        sameName->color = color;
        ++userPresentationRevision;
        return sameName->id;
    }

    while (std::any_of(users.begin(), users.end(), [id = nextUserId](const message_ticker::UserProfile& user) {
        return user.id == id;
    })) {
        ++nextUserId;
    }
    const message_ticker::UserId id = nextUserId++;
    UpsertUser({id, std::move(displayName), color, true});
    return id;
}

bool DroneSwarm::RemoveUser(const message_ticker::UserId id) {
    const auto user = std::find_if(users.begin(), users.end(), [id](const message_ticker::UserProfile& candidate) {
        return candidate.id == id;
    });
    if (user == users.end() || !user->active) {
        return false;
    }

    // Archive the profile rather than deleting messages it authored. Historic
    // messages retain their name/color and all derived views stay consistent.
    user->active = false;
    ++userPresentationRevision;
    if (liveDraftAuthorId.has_value() && liveDraftAuthorId.value() == id) {
        liveDraftAuthorId.reset();
        displayText.clear();
    }
    AssignDroneTargets();
    return true;
}

message_ticker::MessageId DroneSwarm::AppendMessage(
    const message_ticker::UserId authorId,
    std::string text,
    const std::int64_t sentAtUnixMilliseconds) {
    const auto author = std::find_if(users.begin(), users.end(), [authorId](const message_ticker::UserProfile& user) {
        return user.id == authorId && user.active;
    });
    if (author == users.end() || !HasVisibleText(text)) {
        return 0;
    }

    const message_ticker::MessageId id = nextMessageId++;
    messages.push_back({id, authorId, std::move(text), sentAtUnixMilliseconds, nextMessageSequence++});
    ++messageRevision;
    displayText.clear();
    liveDraftAuthorId.reset();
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
    const message_ticker::UserId authorId = users.empty() ? 0 : users.front().id;
    SetLiveDraft(authorId, std::move(text));
}

void DroneSwarm::SetLiveDraft(const message_ticker::UserId authorId, std::string text) {
    text = UppercaseAscii(std::move(text));
    const std::optional<message_ticker::UserId> nextAuthor = !text.empty() && authorId != 0
                                                                 ? std::optional<message_ticker::UserId>(authorId)
                                                                 : std::nullopt;
    if (displayText == text && liveDraftAuthorId == nextAuthor) {
        return;
    }
    displayText = std::move(text);
    liveDraftAuthorId = nextAuthor;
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
    RebuildDisplayPixelCells();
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

std::vector<DroneSwarm::DisplayLine> DroneSwarm::GetHistoryDisplayLines() {
    std::vector<DisplayLine> lines;
    const std::vector<std::string> wrappedLines = GetWrappedDisplayLines();
    lines.reserve(wrappedLines.size());

    for (const std::string& text : wrappedLines) {
        DisplayLine line;
        line.reserve(text.size());
        for (const char character : text) {
            line.push_back({character, droneDisplayColor});
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

std::size_t DroneSwarm::GetTickerViewportCharacterCapacity() const {
    // CSV glyphs have variable advances. Padding for every CSV column is a
    // deliberately conservative bound: the reel is therefore always longer
    // than both the shared ImGui and physical drone viewport, even if a line
    // happens to contain only narrow characters.
    const std::size_t columns = static_cast<std::size_t>(std::max(1, displayMaxWidth));
    const std::size_t lines = static_cast<std::size_t>(std::max(1, displayMaxLines));
    if (columns > std::numeric_limits<std::size_t>::max() / lines) {
        return std::numeric_limits<std::size_t>::max();
    }
    return columns * lines;
}

int DroneSwarm::GetSlotsPerLine() const {
    return std::max(1, displayMaxWidth / std::max(1, glyphSlotColumns));
}

int DroneSwarm::GetRequiredDronesForFullGrid() const {
    // One staged drone owns every possible CSV pixel. That includes blank
    // pixels, which is what lets the next glyph appear immediately by only
    // changing visibility and color instead of flying a new formation.
    const long long required =
        static_cast<long long>(std::max(1, displayMaxWidth)) *
        std::max(1, displayMaxLines) *
        std::max(1, fontRows);
    return required > std::numeric_limits<int>::max()
               ? std::numeric_limits<int>::max()
               : static_cast<int>(required);
}

int DroneSwarm::GetGlyphAdvance(const char character) const {
    const char upper = UppercaseAsciiCharacter(character);
    const auto width = charWidthMap.find(upper);
    if (width != charWidthMap.end()) {
        return std::max(1, width->second);
    }
    return upper == ' ' ? 1 : std::max(1, glyphSlotColumns);
}

void DroneSwarm::RebuildDisplayPixelCells() {
    glyphSlotColumns = 1;
    fontRows = 7;
    for (const auto& [character, width] : charWidthMap) {
        (void)character;
        glyphSlotColumns = std::max(glyphSlotColumns, width);
    }
    for (const auto& [character, pixels] : charPixelMap) {
        (void)character;
        for (const FontPixel& pixel : pixels) {
            fontRows = std::max(fontRows, pixel.rowIndex + 1);
        }
    }

    // Provision complete vertical columns across every configured line. This
    // is intentionally all-or-nothing per CSV column, so a low drone count
    // never creates a partially formed character.
    const int cellsPerColumn = std::max(1, displayMaxLines) * std::max(1, fontRows);
    stagedDisplayColumns = std::min(
        std::max(1, displayMaxWidth),
        totalDrones / std::max(1, cellsPerColumn));

    displayPixelCells.clear();
    displayPixelCells.reserve(stagedDisplayColumns * std::max(1, displayMaxLines) * std::max(1, fontRows));
    int nextDrone = 0;
    int nextId = 0;
    for (int line = 0; line < std::max(1, displayMaxLines); ++line) {
        for (int column = 0; column < stagedDisplayColumns; ++column) {
            for (int row = 0; row < std::max(1, fontRows); ++row) {
                displayPixelCells.push_back({nextId++, nextDrone++, line, column, row});
            }
        }
    }
    activeDroneCount = static_cast<int>(displayPixelCells.size());
}

void DroneSwarm::RefreshTickerFrame() {
    tickerFrame = {};
    tickerFrame.columnCount = std::max(1, displayMaxWidth);
    tickerFrame.lineCount = std::max(1, displayMaxLines);

    std::string draftText;
    message_ticker::Rgba8 draftColor{
        droneDisplayColor.r,
        droneDisplayColor.g,
        droneDisplayColor.b,
        droneDisplayColor.a,
    };
    if (liveDraftAuthorId.has_value() && !displayText.empty()) {
        const auto user = std::find_if(users.begin(), users.end(), [id = liveDraftAuthorId.value()](const auto& profile) {
            return profile.id == id;
        });
        const std::string name = user == users.end() ? "UNKNOWN" : UppercaseAscii(user->displayName);
        draftText = name + ": " + UppercaseAscii(displayText);
        if (user != users.end()) {
            draftColor = user->color;
        }
    }

    const int messageLineCount = draftText.empty()
                                     ? tickerFrame.lineCount
                                     : std::max(0, tickerFrame.lineCount - 1);
    std::size_t reelIndex = 0;
    for (int line = 0; line < messageLineCount && tickerDrivesDisplay && !tickerCells.empty(); ++line) {
        int column = 0;
        while (column < tickerFrame.columnCount) {
            const message_ticker::ReelCell& cell = tickerCells[(tickerOffset + reelIndex) % tickerCells.size()];
            const int advance = std::min(tickerFrame.columnCount, GetGlyphAdvance(cell.character));
            if (column + advance > tickerFrame.columnCount) {
                break;
            }
            tickerFrame.cells.push_back({cell, line, column, advance, false});
            column += advance;
            ++reelIndex;
        }
    }

    if (draftText.empty()) {
        return;
    }

    // The final/bottom visual line is always the typing preview. Keep the
    // newest suffix when it exceeds the width so the latest keystrokes remain
    // visible without wrapping into ticker lines above it.
    std::size_t firstCharacter = draftText.size();
    int usedColumns = 0;
    while (firstCharacter > 0) {
        const int advance = GetGlyphAdvance(draftText[firstCharacter - 1]);
        if (usedColumns + advance > tickerFrame.columnCount) {
            break;
        }
        usedColumns += advance;
        --firstCharacter;
    }
    int column = 0;
    const int typingLine = tickerFrame.lineCount - 1;
    for (std::size_t index = firstCharacter; index < draftText.size(); ++index) {
        const char character = draftText[index];
        const int advance = std::min(tickerFrame.columnCount, GetGlyphAdvance(character));
        if (column + advance > tickerFrame.columnCount) {
            break;
        }
        tickerFrame.cells.push_back({
            {character, draftColor, true},
            typingLine,
            column,
            advance,
            true,
        });
        column += advance;
    }
}

Vector3 DroneSwarm::GetDisplayPixelLocalPosition(
    const DisplayPixelCell& cell,
    const float localDepth) const {
    const float lineBaseY = static_cast<float>(displayMaxLines - 1 - cell.line) *
                             static_cast<float>(fontRows + kLineGapSpacing) * spacing;
    const float invertedRow = static_cast<float>(fontRows) - static_cast<float>(cell.row) - 0.5f;
    return {
        (static_cast<float>(cell.column) + 0.5f) * spacing,
        lineBaseY + invertedRow * spacing,
        localDepth,
    };
}

bool DroneSwarm::HasDisplayCell(const int line, const int column, const int row) const {
    return line >= 0 && line < displayMaxLines &&
           column >= 0 && column < stagedDisplayColumns &&
           row >= 0 && row < fontRows;
}

void DroneSwarm::StageDisplayPixelCells(const Matrix& transform) {
    activeDroneCount = static_cast<int>(displayPixelCells.size());
    const float depthSeparation = std::max(2.0f * radius + 0.10f, spacing * 0.55f);
    constexpr int kStagingBands = 3;
    for (const DisplayPixelCell& cell : displayPixelCells) {
        Drone& drone = drones[cell.droneIndex];
        drone.SetCharacterSlotId(cell.id);
        drone.SetDisplayCell(true);
        drone.SetDisplayVisible(false);
        drone.SetCharID(-1);
        drone.SetDisplayColor(droneColor);
        if (isSwarmActive) {
            const Vector3 target = Vector3Transform(GetDisplayPixelLocalPosition(cell, 0.0f), transform);
            const float shallowDepth = -depthSeparation * static_cast<float>(1 + (cell.id % kStagingBands));
            const Vector3 staging = Vector3Transform(GetDisplayPixelLocalPosition(cell, shallowDepth), transform);
            drone.SetFlightPath(target, staging);
        } else {
            drone.SetTargetPosition(drone.GetHomePosition());
        }
    }

    // Surplus drones remain at their home pads. They are never sent to a
    // distant holding rack, which avoids needless flights and keeps the
    // staged display raster the only airborne ticker formation.
    for (int index = activeDroneCount; index < totalDrones; ++index) {
        Drone& drone = drones[index];
        drone.SetCharacterSlotId(-1);
        // Hide surplus drones while the staged raster is active. They remain
        // at their home pads rather than forming a second moving/holding
        // formation behind the ticker.
        drone.SetDisplayCell(true);
        drone.SetDisplayVisible(false);
        drone.SetCharID(-1);
        drone.SetDisplayColor(droneColor);
        drone.SetTargetPosition(drone.GetHomePosition());
    }
}

void DroneSwarm::ApplyTickerFrameToDisplayCells() {
    for (const DisplayPixelCell& cell : displayPixelCells) {
        Drone& drone = drones[cell.droneIndex];
        drone.SetCharID(-1);
        drone.SetDisplayVisible(false);
        drone.SetDisplayColor(droneColor);
    }

    int characterId = 0;
    for (const message_ticker::TickerFrameCell& frameCell : tickerFrame.cells) {
        const char glyphCharacter = UppercaseAsciiCharacter(frameCell.cell.character);
        const auto pixels = charPixelMap.find(glyphCharacter);
        if (pixels == charPixelMap.end()) {
            continue;
        }

        bool completeGlyph = false;
        for (const FontPixel& pixel : pixels->second) {
            if (pixel.droneOn) {
                completeGlyph = true;
                if (!HasDisplayCell(frameCell.line, frameCell.column + pixel.colIndex, pixel.rowIndex)) {
                    completeGlyph = false;
                    break;
                }
            }
        }
        if (!completeGlyph) {
            continue;
        }

        const Color color = frameCell.cell.hasMessageColor
                                ? Color{
                                      frameCell.cell.color.r,
                                      frameCell.cell.color.g,
                                      frameCell.cell.color.b,
                                      frameCell.cell.color.a,
                                  }
                                : droneDisplayColor;
        for (const FontPixel& pixel : pixels->second) {
            if (!pixel.droneOn) {
                continue;
            }
            const int column = frameCell.column + pixel.colIndex;
            const int droneIndex = ((frameCell.line * stagedDisplayColumns + column) * fontRows) + pixel.rowIndex;
            Drone& drone = drones[droneIndex];
            drone.SetCharID(characterId);
            drone.SetDisplayVisible(true);
            drone.SetDisplayColor(color);
        }
        ++characterId;
    }
}

void DroneSwarm::AssignTickerDroneTargets(const Matrix& transform) {
    RefreshTickerFrame();
    StageDisplayPixelCells(transform);
    ApplyTickerFrameToDisplayCells();
}

bool DroneSwarm::IsTickerFormationComplete() const {
    if (!isSwarmActive) {
        return false;
    }
    // With too few drones for even one full CSV column the physical display
    // is intentionally blank, but the ImGui ticker must not freeze forever.
    if (activeDroneCount <= 0) {
        return true;
    }
    for (int index = 0; index < activeDroneCount; ++index) {
        if (!drones[index].IsFlightPlanComplete()) {
            return false;
        }
    }
    return true;
}

float DroneSwarm::GetMinimumPlannedHeight() const {
    if (!isSwarmActive || activeDroneCount <= 0) {
        return -1.0f;
    }
    float minimum = std::numeric_limits<float>::max();
    for (int index = 0; index < activeDroneCount; ++index) {
        minimum = std::min(minimum, drones[index].GetTargetPosition().y);
    }
    return minimum;
}

float DroneSwarm::GetMaximumPlannedHeight() const {
    if (!isSwarmActive || activeDroneCount <= 0) {
        return -1.0f;
    }
    float maximum = -std::numeric_limits<float>::max();
    for (int index = 0; index < activeDroneCount; ++index) {
        maximum = std::max(maximum, drones[index].GetMaximumPlannedHeight());
    }
    return maximum;
}

bool DroneSwarm::SetTickerReelView(const message_ticker::TickerState& state) {
    const std::span<const message_ticker::ReelCell> nextCells(state.reel.cells);
    const bool nextDrivesDisplay = !nextCells.empty();
    const std::size_t nextOffset = nextCells.empty() ? 0 : state.offset % nextCells.size();

    if (tickerDrivesDisplay == nextDrivesDisplay &&
        tickerCells.data() == nextCells.data() &&
        tickerCells.size() == nextCells.size() &&
        tickerOffset == nextOffset &&
        tickerReelRevision == state.reelRevision) {
        return false;
    }

    tickerCells = nextCells;
    tickerOffset = nextOffset;
    tickerReelRevision = state.reelRevision;
    tickerDrivesDisplay = nextDrivesDisplay;
    AssignDroneTargets();
    return true;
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
    SetTickerGeometry(tickerColumnCount + amount, displayMaxLines);
}

void DroneSwarm::AdjustDisplayLines(int amount) {
    SetTickerGeometry(tickerColumnCount, displayMaxLines + amount);
}

void DroneSwarm::SetTickerGeometry(int columnCount, int lineCount) {
    columnCount = std::max(10, columnCount);
    lineCount = std::max(1, lineCount);
    if (tickerColumnCount == columnCount && displayMaxLines == lineCount) {
        return;
    }
    tickerColumnCount = columnCount;
    displayMaxWidth = columnCount;
    displayMaxLines = lineCount;
    RebuildDisplayPixelCells();
    AssignDroneTargets();
}

void DroneSwarm::SetDisplayMaxWidth(const int width) {
    SetTickerGeometry(width, displayMaxLines);
}

void DroneSwarm::SetDisplayMaxLines(int lines) {
    SetTickerGeometry(tickerColumnCount, lines);
}

void DroneSwarm::SetDisplayGridVisible(const bool visible) { displayToggle = !visible; }
bool DroneSwarm::IsDisplayGridVisible() const { return !displayToggle; }
