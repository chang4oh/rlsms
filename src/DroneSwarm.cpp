#include "DroneSwarm.h"
#include "raymath.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <numeric>
#include <sstream>
#include <iostream>

// Extra vertical gap (in units of `spacing`) inserted between two stacked
// display lines. Every line gets this gap above it EXCEPT the bottom-most
// ("last") line in the wrapped-lines list, which sits flush with no line
// below it to separate from.
static constexpr float kLineGapSpacing = 2.0f;
// Launch one ground-grid row at a time. This is intentionally long enough to
// be visible rather than the old near-simultaneous 0.02 second stagger.
static constexpr float kTakeoffRowStaggerSeconds = 0.35f;

namespace {

// Native CSV glyphs are packed at their exact drawn width. Leave one blank
// physical column between adjacent visible characters so a word remains
// readable while keeping the final character free of trailing padding.
constexpr int kCharacterGapColumns = 1;

// The seven display rows do not consume drones evenly.  Express the desired
// 110% / 90% / 90% / 110% / 90% / 90% / 120% split as integer units so queue
// allocation is exact and repeatable: the units add up to 700%, the same
// total as seven unweighted rows.
constexpr std::array<int, 7> kSevenRowQueueWeights{
    11, 9, 9, 11, 9, 9, 12,
};

std::vector<int> AllocateQueueRows(const int droneCount, const int rowCount, const int lane) {
    std::vector<int> weights(static_cast<std::size_t>(rowCount), 1);
    if (rowCount == static_cast<int>(kSevenRowQueueWeights.size())) {
        std::copy(kSevenRowQueueWeights.begin(), kSevenRowQueueWeights.end(), weights.begin());
    }

    const int totalWeight = std::accumulate(weights.begin(), weights.end(), 0);
    std::vector<int> allocation(static_cast<std::size_t>(rowCount), 0);
    std::vector<int> remainders(static_cast<std::size_t>(rowCount), 0);
    int assigned = 0;
    for (int row = 0; row < rowCount; ++row) {
        const long long weightedCount =
            static_cast<long long>(droneCount) * weights[static_cast<std::size_t>(row)];
        allocation[static_cast<std::size_t>(row)] =
            static_cast<int>(weightedCount / totalWeight);
        remainders[static_cast<std::size_t>(row)] =
            static_cast<int>(weightedCount % totalWeight);
        assigned += allocation[static_cast<std::size_t>(row)];
    }

    // Largest-remainder allocation conserves every drone.  When two rows
    // have the same fractional remainder, rotate the tie start by lane so
    // equal-demand rows are not permanently favored by their array order in
    // a multi-line display.
    std::vector<int> rankedRows(static_cast<std::size_t>(rowCount));
    std::iota(rankedRows.begin(), rankedRows.end(), 0);
    const int tieStart = rowCount == 0 ? 0 : (lane * 4) % rowCount;
    std::stable_sort(rankedRows.begin(), rankedRows.end(),
        [&remainders, rowCount, tieStart](const int left, const int right) {
            const int leftRemainder = remainders[static_cast<std::size_t>(left)];
            const int rightRemainder = remainders[static_cast<std::size_t>(right)];
            if (leftRemainder != rightRemainder) {
                return leftRemainder > rightRemainder;
            }
            const int leftDistance = (left - tieStart + rowCount) % rowCount;
            const int rightDistance = (right - tieStart + rowCount) % rowCount;
            return leftDistance < rightDistance;
        });
    for (int extra = 0; extra < droneCount - assigned; ++extra) {
        const int row = rankedRows[static_cast<std::size_t>(extra)];
        ++allocation[static_cast<std::size_t>(row)];
    }
    return allocation;
}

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
        float rowDelay = r * kTakeoffRowStaggerSeconds;

        for (int c = 0; c < cols; c++) {
            float homeX = c * spacing - halfWidth;
            float homeY = 0.0f + radius;
            float homeZ = r * spacing - halfDepth;

            drones.emplace_back(Vector3{ homeX, homeY, homeZ }, rowDelay);
        }
    }
    RebuildCharacterSlots();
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
        const float rowDelay = row * kTakeoffRowStaggerSeconds;
        for (int col = 0; col < cols && static_cast<int>(drones.size()) < count; ++col) {
            const Vector3 home{
                col * spacing - halfWidth,
                radius,
                row * spacing - halfDepth,
            };
            drones.emplace_back(home, rowDelay);
        }
    }
    RebuildCharacterSlots();
    AssignDroneTargets();
}

Matrix DroneSwarm::GetDisplayTransform() const {
    Matrix rot = MatrixRotateXYZ(displayRotation);
    Matrix trans = MatrixTranslate(displayOffset.x, displayOffset.y, displayOffset.z);
    return MatrixMultiply(rot, trans);
}

void DroneSwarm::AssignDroneTargets() {
    const Matrix transform = GetDisplayTransform();
    // There is one display path now.  Before the first message reel binds it
    // simply seeds an all-dark queue; legacy message-history placement never
    // gets a chance to assign a competing formation.
    AssignTickerDroneTargets(transform);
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
    std::vector<Matrix> formingNeutralTransforms;
    std::vector<Matrix> parkedNeutralTransforms;

    formingNeutralTransforms.reserve(drones.size());
    parkedNeutralTransforms.reserve(drones.size());

    // A physical pixel owns its own LED. As soon as a queue drone is assigned
    // to a lit display cell, turn it on—including during its short ingress
    // path. Waiting-line drones never receive DisplayVisible, so they remain
    // neutral. This deliberately has no arrival/whole-glyph gate: the LED is
    // the visible indication that the drone is entering and participating in
    // the display.
    for (int i = 0; i < drones.size(); i++) {
        Matrix scale = MatrixScale(lightSpread, lightSpread, lightSpread);
        Vector3 pos = drones[i].GetPosition();
        Matrix trans = MatrixTranslate(pos.x, pos.y, pos.z);
        Matrix finalTransform = MatrixMultiply(scale, trans);

        int id = drones[i].GetCharID();

        const bool isLitDisplayDrone =
            i < activeDroneCount && isSwarmActive && id != -1 &&
            drones[i].IsDisplayVisible();
        if (isLitDisplayDrone) {
            displayTransformsByColor[PackColor(drones[i].GetDisplayColor())].push_back(finalTransform);
        } else if (drones[i].IsDisplayVisible()) {
            formingNeutralTransforms.push_back(finalTransform);
        } else {
            parkedNeutralTransforms.push_back(finalTransform);
        }
    }

    // The deepest parked layer remains visible only as a very subtle spatial
    // reference. Draw neutrals before LEDs so arrived display pixels are
    // never visually washed out by a later neutral batch.
    if (!parkedNeutralTransforms.empty()) {
        // Visible enough to show the support formation, but still below
        // Raylib's DARKGRAY so it never competes with an arrived LED pixel.
        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = {68, 71, 77, 255};
        DrawMeshInstanced(
            droneMesh,
            droneMaterial,
            parkedNeutralTransforms.data(),
            static_cast<int>(parkedNeutralTransforms.size()));
    }
    if (!formingNeutralTransforms.empty()) {
        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = {88, 92, 101, 255};
        DrawMeshInstanced(
            droneMesh,
            droneMaterial,
            formingNeutralTransforms.data(),
            static_cast<int>(formingNeutralTransforms.size()));
    }

    // Render display pixels last with their source/message color.
    for (const auto& [packedColor, transforms] : displayTransformsByColor) {
        if (transforms.empty()) {
            continue;
        }
        droneMaterial.maps[MATERIAL_MAP_DIFFUSE].color = UnpackColor(packedColor);
        DrawMeshInstanced(droneMesh, droneMaterial, transforms.data(), static_cast<int>(transforms.size()));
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
void DroneSwarm::ToggleSwarmActive() {
    isSwarmActive = !isSwarmActive;
    for (Drone& drone : drones) {
        if (isSwarmActive) {
            drone.TriggerTakeoff();
        } else {
            drone.TriggerLanding();
        }
    }
    AssignDroneTargets();
}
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
    if (awaitingSubmittedMessageHandoff) {
        // The physical draft is already travelling across the display. When
        // the message reel refreshes, continue after this saved copy rather
        // than injecting its first column back at the right edge.
        submittedMessageHandoffId = id;
        awaitingSubmittedMessageHandoff = false;
    }
    ++messageRevision;
    displayText.clear();
    liveDraftAuthorId.reset();
    scrollIndex = 0;
    // Do not clear or reseed the visible typing formation here.  Enter is a
    // handoff: Runner calls BeginDisplayLoop so the exact on-screen draft
    // keeps moving left before the rebuilt message reel feeds the right edge.
    if (queuePlaybackMode != QueuePlaybackMode::Typing) {
        AssignDroneTargets();
    }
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
    // An empty buffer can still be an actively edited draft.  Only a missing
    // author means the typing presence itself ended; this prevents Backspace
    // on the final character from starting the loop before idle/Enter.
    const std::optional<message_ticker::UserId> nextAuthor = authorId != 0
                                                                 ? std::optional<message_ticker::UserId>(authorId)
                                                                 : std::nullopt;
    if (displayText == text && liveDraftAuthorId == nextAuthor &&
        (nextAuthor.has_value() || queuePlaybackMode != QueuePlaybackMode::Typing)) {
        return;
    }
    const std::string previousText = displayText;
    const std::optional<message_ticker::UserId> previousAuthor = liveDraftAuthorId;
    const QueuePlaybackMode previousPlaybackMode = queuePlaybackMode;
    displayText = std::move(text);
    liveDraftAuthorId = nextAuthor;
    scrollIndex = 0;

    // An explicit loss of typing presence is a handoff, never an erase.  A
    // normal empty draft remains in Typing mode and simply leaves the board
    // dark while the user continues editing.
    if (!nextAuthor.has_value()) {
        if (queuePlaybackMode == QueuePlaybackMode::Typing) {
            BeginDisplayLoop();
        }
        return;
    }

    const auto user = std::find_if(users.begin(), users.end(), [authorId](const auto& profile) {
        return profile.id == authorId;
    });
    const Color color = user == users.end()
                            ? droneDisplayColor
                            : Color{user->color.r, user->color.g, user->color.b, user->color.a};
    const int columnsPerLine = std::max(1, tickerColumnCount);
    const std::size_t visibleColumns =
        static_cast<std::size_t>(columnsPerLine) * static_cast<std::size_t>(std::max(1, displayMaxLines));

    // A live edit is a source-tail operation, not a formation rebuild.  The
    // portion already admitted by the shared clock is visual history and must
    // continue left exactly as it was.  This also means a word-gap setting is
    // prospective: old spaces retain their existing physical width while a
    // newly typed space uses the new value.
    const bool continuesExistingTyping =
        previousPlaybackMode == QueuePlaybackMode::Typing &&
        previousAuthor == nextAuthor &&
        queueDisplayInitialized &&
        activeDisplayColumns.size() == visibleColumns &&
        typingDraftCharacterEnds.size() == previousText.size();
    const bool appendsAtEnd =
        displayText.size() > previousText.size() &&
        std::equal(previousText.begin(), previousText.end(), displayText.begin());
    const bool removesFromEnd =
        displayText.size() < previousText.size() &&
        std::equal(displayText.begin(), displayText.end(), previousText.begin());

    if (continuesExistingTyping) {
        const std::size_t admittedColumns = std::min(nextTypingColumn, typingColumnStream.size());
        auto appendDraftSegment = [this, &color, hasColor = user != users.end()](const std::string_view segment) {
            if (segment.empty()) {
                return;
            }

            std::vector<DisplayColumnTemplate> appended =
                BuildPhysicalColumns(segment, color, hasColor);
            std::size_t highestExistingGlyphId = 0;
            for (const DisplayColumnTemplate& column : typingColumnStream) {
                highestExistingGlyphId = std::max(highestExistingGlyphId, column.glyphId);
            }
            for (DisplayColumnTemplate& column : appended) {
                if (column.glyphId != 0) {
                    column.glyphId += highestExistingGlyphId;
                }
            }

            const std::size_t streamStart = typingColumnStream.size();
            for (std::size_t index = 0; index < appended.size(); ++index) {
                const bool glyphEndsHere =
                    appended[index].glyphId != 0 &&
                    (index + 1 == appended.size() ||
                     appended[index + 1].glyphId != appended[index].glyphId);
                if (glyphEndsHere) {
                    typingDraftCharacterEnds.push_back(streamStart + index + 1);
                }
            }
            typingColumnStream.insert(
                typingColumnStream.end(),
                std::make_move_iterator(appended.begin()),
                std::make_move_iterator(appended.end()));
        };

        if (appendsAtEnd) {
            const std::string_view appendedText = std::string_view(displayText).substr(previousText.size());
            const bool needsCharacterGap =
                !previousText.empty() && !appendedText.empty() &&
                UppercaseAsciiCharacter(previousText.back()) != ' ' &&
                UppercaseAsciiCharacter(appendedText.front()) != ' ';
            const std::size_t previousDraftEnd =
                typingDraftCharacterEnds.empty() ? 0 : typingDraftCharacterEnds.back();
            const bool enteredGapAlreadyFollowsTheDraft =
                previousDraftEnd < typingColumnStream.size() &&
                previousDraftEnd < admittedColumns &&
                typingColumnStream[previousDraftEnd].glyphId == 0;
            if (needsCharacterGap && !enteredGapAlreadyFollowsTheDraft) {
                for (int gap = 0; gap < kCharacterGapColumns; ++gap) {
                    typingColumnStream.push_back(MakeBlankDisplayColumn());
                }
            }
            appendDraftSegment(appendedText);
        } else if (removesFromEnd) {
            const std::size_t desiredSourceEnd = displayText.empty()
                                                     ? 0
                                                     : typingDraftCharacterEnds[displayText.size() - 1];
            // A partially entered deleted glyph remains as visual history,
            // but its remaining columns never enter from the right again.
            typingColumnStream.resize(std::max(admittedColumns, desiredSourceEnd));
            typingDraftCharacterEnds.resize(displayText.size());
        } else {
            // Mid-string replacement is uncommon in the compact composer.
            // Preserve what is already in flight, then let the revised draft
            // enter after it rather than snapping the formation back.
            typingColumnStream.resize(admittedColumns);
            typingDraftCharacterEnds.clear();
            appendDraftSegment(displayText);
        }

        nextTypingColumn = std::min(admittedColumns, typingColumnStream.size());
        typingTextColumnCount = typingColumnStream.size();
        queuePlaybackMode = QueuePlaybackMode::Typing;
        deferredLoopColumnStream.clear();
        deferredLoopColumnStreamsByLine.clear();
        deferredLoopNextColumnsByLine.clear();
        handoffColumnsRemaining = 0;
        awaitingSubmittedMessageHandoff = false;
        submittedMessageHandoffId.reset();
        // This only forgets a reservation for an unentered tail glyph. It
        // never releases a drone or changes the active display formation.
        pendingGlyphAdmissions.clear();

        if (tickerDrivesDisplay) {
            AssignDroneTargets();
        }
        return;
    }

    std::vector<DisplayColumnTemplate> typedColumns;
    if (!displayText.empty()) {
        typedColumns = BuildPhysicalColumns(displayText, color, user != users.end());
    }
    typingDraftCharacterEnds.clear();
    for (std::size_t index = 0; index < typedColumns.size(); ++index) {
        if (typedColumns[index].glyphId != 0 &&
            (index + 1 == typedColumns.size() ||
             typedColumns[index + 1].glyphId != typedColumns[index].glyphId)) {
            typingDraftCharacterEnds.push_back(index + 1);
        }
    }
    typingTextColumnCount = typedColumns.size();
    typingColumnStream = std::move(typedColumns);
    queuePlaybackMode = QueuePlaybackMode::Typing;
    deferredLoopColumnStream.clear();
    deferredLoopColumnStreamsByLine.clear();
    deferredLoopNextColumnsByLine.clear();
    handoffColumnsRemaining = 0;
    awaitingSubmittedMessageHandoff = false;
    submittedMessageHandoffId.reset();

    const bool wasLiveDraft = previousAuthor.has_value() &&
                              queueDisplayInitialized &&
                              previousPlaybackMode == QueuePlaybackMode::Typing;
    // A completely dark board is the one safe time to rebuild the simple
    // seven-row waiting lines for a new source. It is deliberately never
    // used by the typing-to-loop handoff below, where visible drones must
    // keep their current row FIFO order.
    const bool canRebalanceIdleLanes =
        !wasLiveDraft && queueDisplayInitialized && GetActiveDisplayDroneCount() == 0;
    if (wasLiveDraft) {
        // Editing existing text or changing author/color is not an append.
        // Clear only in that recovery case so stale columns cannot remain in
        // the word; ordinary takeover from history keeps moving naturally.
        ReleaseActiveDisplayColumnsToQueue();
    }
    if (canRebalanceIdleLanes) {
        const int lineCount = std::max(1, displayMaxLines);
        const int typingLine = lineCount - 1;
        std::vector<std::vector<DisplayColumnTemplate>> typingLaneSources(
            static_cast<std::size_t>(lineCount),
            std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
        typingLaneSources[static_cast<std::size_t>(typingLine)] =
            typingColumnStream.empty()
                ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                : typingColumnStream;
        InitializeQueueLanes(&typingLaneSources);
        const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
        SeedQueueDisplay(blanks, true, 0, true);
    } else if (!queueDisplayInitialized || wasLiveDraft) {
        const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
        SeedQueueDisplay(blanks, true, 0, wasLiveDraft);
    }
    nextTypingColumn = 0;
    pendingGlyphAdmissions.assign(1, {});

    // Typing only extends the source stream. Admission is owned exclusively
    // by Runner's physical-column clock, the same clock used by the message
    // loop. This prevents rapid keystrokes from moving the display faster
    // than its selected constant speed.

    if (tickerDrivesDisplay) {
        AssignDroneTargets();
    }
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
    const std::string submittedText = displayText;
    BeginDisplayLoopForSubmission();
    if (AppendMessage(authorId, submittedText, static_cast<std::int64_t>(GetTime() * 1000.0)) == 0) {
        // Invalid/empty submissions should leave the user in typing mode.
        SetLiveDraft(authorId, submittedText);
    }
}

// ================= Data Loading & Wrap Logic =================

std::vector<std::string> DroneSwarm::ParseCSVLine(const std::string& line) {
    std::vector<std::string> result;
    std::string field;
    bool inQuotes = false;
    for (std::size_t index = 0; index < line.size(); ++index) {
        const char character = line[index];
        if (character == '"') {
            // RFC-style escaped quotes (`""`) matter here because the font
            // CSV contains a drawable double-quote glyph.  The former toggle
            // parser lost that glyph even though the input UI permits it.
            if (inQuotes && index + 1 < line.size() && line[index + 1] == '"') {
                field.push_back('"');
                ++index;
                // The source font contains a tolerated three-quote variant
                // for the `"` glyph (`"""`). Treat an escaped quote directly
                // before a delimiter as the end of that field as well as the
                // normal four-quote RFC form.
                if (index + 1 >= line.size() || line[index + 1] == ',') {
                    inQuotes = false;
                }
            } else {
                inQuotes = !inQuotes;
            }
        } else if (character == ',' && !inQuotes) {
            result.push_back(field);
            field.clear();
        } else {
            field.push_back(character);
        }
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

    for (const auto& pixel : fontData) {
        charPixelMap[pixel.character].push_back(pixel);
        // A glyph occupies exactly its native CSV columns. Word spacing is
        // controlled separately, so no hidden trailing column is appended.
        const int minWidthNeeded = pixel.colIndex + 1;
        auto it = charWidthMap.find(pixel.character);
        if (it == charWidthMap.end() || minWidthNeeded > it->second) {
            charWidthMap[pixel.character] = minWidthNeeded;
        }
    }
    RebuildCharacterSlots();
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
    // The message reel uses this only to add safe blank padding.  The
    // viewport itself is measured in physical CSV columns across every line.
    const std::size_t columns = static_cast<std::size_t>(std::max(1, tickerColumnCount));
    const std::size_t lines = static_cast<std::size_t>(std::max(1, displayMaxLines));
    if (columns > std::numeric_limits<std::size_t>::max() / lines) {
        return std::numeric_limits<std::size_t>::max();
    }
    return columns * lines;
}

int DroneSwarm::GetSlotsPerLine() const {
    return std::max(1, tickerColumnCount);
}

int DroneSwarm::GetCharacterPoolDroneCount() const {
    int count = 0;
    for (const CharacterSlot& slot : characterSlots) {
        count += static_cast<int>(slot.droneIndices.size());
    }
    return count;
}

int DroneSwarm::GetSmallestCharacterPoolSize() const {
    if (characterSlots.empty()) {
        return 0;
    }
    int smallest = std::numeric_limits<int>::max();
    for (const CharacterSlot& slot : characterSlots) {
        smallest = std::min(smallest, static_cast<int>(slot.droneIndices.size()));
    }
    return smallest;
}

int DroneSwarm::GetLargestCharacterPoolSize() const {
    int largest = 0;
    for (const CharacterSlot& slot : characterSlots) {
        largest = std::max(largest, static_cast<int>(slot.droneIndices.size()));
    }
    return largest;
}

int DroneSwarm::GetRequiredDronesForFullGrid() const {
    const long long required =
        static_cast<long long>(GetSlotsPerLine()) *
        std::max(1, displayMaxLines) *
        kAverageDronesPerDisplayColumn;
    return required > std::numeric_limits<int>::max()
               ? std::numeric_limits<int>::max()
               : static_cast<int>(required);
}

int DroneSwarm::GetOptimalDisplayWidthForLines(int lines) const {
    const drone_display::DroneDisplayLayout layout =
        drone_display::CalculateDroneDisplayLayout(
            static_cast<std::size_t>(std::max(0, totalDrones)),
            static_cast<std::size_t>(std::max(1, lines)));
    return layout.columnsPerLine > static_cast<std::size_t>(std::numeric_limits<int>::max())
               ? std::numeric_limits<int>::max()
               : static_cast<int>(layout.columnsPerLine);
}

int DroneSwarm::GetActiveDisplayDroneCount() const {
    int count = 0;
    for (const ActiveDisplayColumn& column : activeDisplayColumns) {
        for (const int droneIndex : column.dronesByRow) {
            if (droneIndex >= 0) {
                ++count;
            }
        }
    }
    return count;
}

int DroneSwarm::GetActiveDisplayDroneCountForLine(const int line) const {
    if (line < 0 || line >= std::max(1, displayMaxLines)) {
        return 0;
    }
    const int columnsPerLine = std::max(1, tickerColumnCount);
    const std::size_t first = static_cast<std::size_t>(line) * columnsPerLine;
    const std::size_t last = std::min(
        activeDisplayColumns.size(), first + static_cast<std::size_t>(columnsPerLine));
    int count = 0;
    for (std::size_t index = first; index < last; ++index) {
        for (const int droneIndex : activeDisplayColumns[index].dronesByRow) {
            if (droneIndex >= 0) {
                ++count;
            }
        }
    }
    return count;
}

int DroneSwarm::GetQueueColumnCount() const {
    const std::size_t height = static_cast<std::size_t>(std::max(1, kQueueColumnHeight));
    std::size_t columns = 0;
    for (const QueueLane& lane : queueLanes) {
        std::size_t laneColumns = 0;
        for (const auto& row : lane.dronesByRow) {
            laneColumns = std::max(laneColumns, row.size());
        }
        columns += laneColumns;
    }
    // The row-aware lane layout normally keeps all seven rows populated. If
    // a small fleet leaves an incomplete final column, retain the useful
    // aggregate diagnostic rather than reporting zero.
    if (columns == 0 && GetTotalQueuedDroneCount() != 0) {
        columns = (GetTotalQueuedDroneCount() + height - 1) / height;
    }
    return columns > static_cast<std::size_t>(std::numeric_limits<int>::max())
               ? std::numeric_limits<int>::max()
               : static_cast<int>(columns);
}

int DroneSwarm::GetGlyphAdvance(const char character) const {
    const char upper = UppercaseAsciiCharacter(character);
    // A visible space is controlled by the operator in physical CSV columns.
    // This is deliberately independent of glyph separation so word spacing
    // can be adjusted without changing the loaded font.
    if (upper == ' ') {
        return std::max(1, wordGapColumns);
    }
    const auto width = charWidthMap.find(upper);
    if (width != charWidthMap.end()) {
        return std::max(1, width->second);
    }
    // Unsupported input remains a single blank physical column.
    return 1;
}

void DroneSwarm::RebuildCharacterSlots() {
    glyphSlotColumns = 1;
    fontRows = 7;
    maxGlyphDrones = 1;
    for (const auto& [character, width] : charWidthMap) {
        (void)character;
        glyphSlotColumns = std::max(glyphSlotColumns, width);
    }
    for (const auto& [character, pixels] : charPixelMap) {
        (void)character;
        int litPixels = 0;
        for (const FontPixel& pixel : pixels) {
            fontRows = std::max(fontRows, pixel.rowIndex + 1);
            if (pixel.droneOn) {
                ++litPixels;
            }
        }
        maxGlyphDrones = std::max(maxGlyphDrones, litPixels);
    }

    // The replacement model is based on native seven-high CSV columns rather
    // than reserving a full fixed pool for every character.  A geometry or
    // fleet-size change repartitions the independent line-owned queues; the
    // source remains the active draft while typing and otherwise comes from
    // the message lanes.
    displayMaxWidth = std::max(1, tickerColumnCount);
    characterSlots.clear();
    queueDisplayInitialized = false;
    activeDisplayColumns.clear();
    queueLanes.clear();

    if (!drones.empty()) {
        const bool typing = queuePlaybackMode == QueuePlaybackMode::Typing &&
                            !typingColumnStream.empty();
        if (typing) {
            // A resize/fleet change must not revert live typing to a static
            // left-anchored word. Recreate a blank board, then replay only
            // the physical columns that had already entered from the right.
            const int lineCount = std::max(1, displayMaxLines);
            std::vector<std::vector<DisplayColumnTemplate>> typingLanes(
                static_cast<std::size_t>(lineCount),
                std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
            typingLanes.back() = typingColumnStream;
            InitializeQueueLanes(&typingLanes);
            const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
            SeedQueueDisplay(blanks, true, 0, true);
            std::size_t replayCursor = 0;
            const std::size_t replayCount = std::min(nextTypingColumn, typingColumnStream.size());
            AdvanceDisplayColumns(typingColumnStream, replayCursor, replayCount, false, false);
            nextTypingColumn = replayCount;
        } else if (!loopColumnStreamsByLine.empty()) {
            SeedQueueDisplayLanes(loopColumnStreamsByLine, true, nextLoopColumnsByLine);
        } else if (!loopColumnStream.empty()) {
            SeedQueueDisplay(loopColumnStream, true, nextLoopColumn);
        }
    }
    activeDroneCount = totalDrones;
    return;

// Retired per-character station allocator retained temporarily for reference
// while the queue model is verified. It is intentionally not compiled or
// callable from the active display path.
#if 0
    // The F6 grid reserves enough physical CSV width for the shared logical
    // station count. The active text itself is packed more tightly per frame
    // using each glyph's true advance (see RefreshTickerFrame()).
    const long long physicalColumns =
        static_cast<long long>(std::max(1, tickerColumnCount)) * std::max(1, glyphSlotColumns);
    displayMaxWidth = physicalColumns > std::numeric_limits<int>::max()
                          ? std::numeric_limits<int>::max()
                          : static_cast<int>(physicalColumns);

    const int slotsPerLine = GetSlotsPerLine();
    const long long requestedSlotCount =
        static_cast<long long>(slotsPerLine) * std::max(1, displayMaxLines);
    const int fullDensitySlotCount = totalDrones / std::max(1, maxGlyphDrones);
    // A normal station is always able to form the densest CSV glyph.  If the
    // whole swarm is smaller than that one glyph, retain one adaptive station
    // so the smaller glyphs that do fit can still use every drone; a dense
    // glyph remains blank rather than being drawn partially.
    int slotCount = std::min(
        static_cast<int>(std::min<long long>(requestedSlotCount, std::numeric_limits<int>::max())),
        fullDensitySlotCount);
    if (slotCount == 0 && totalDrones > 0 && requestedSlotCount > 0) {
        slotCount = 1;
    }

    characterSlots.clear();
    characterSlots.reserve(std::max(0, slotCount));
    int nextSlot = 0;
    // Fill by column first, with the final (typing) line first within each
    // column. A reduced swarm therefore preserves the dedicated live-draft
    // row before it spends its remaining pools on older ticker rows.
    for (int column = 0; column < slotsPerLine && nextSlot < slotCount; ++column) {
        for (int lineOffset = 0;
             lineOffset < std::max(1, displayMaxLines) && nextSlot < slotCount;
             ++lineOffset) {
            const int line = std::max(1, displayMaxLines) - 1 - lineOffset;
            characterSlots.push_back({
                nextSlot,
                line,
                column,
                {},
            });
            ++nextSlot;
        }
    }

    // Divide the whole swarm over the drawable stations.  For example, 116
    // drones and six stations becomes 20,20,19,19,19,19—not six fixed
    // 19-drone pools plus two unrelated drones.  Every station remains at
    // least maxGlyphDrones large whenever the requested layout fits.
    if (characterSlots.empty() || drones.empty()) {
        activeDroneCount = 0;
        return;
    }
    const int basePoolSize = totalDrones / static_cast<int>(characterSlots.size());
    const int remainder = totalDrones % static_cast<int>(characterSlots.size());
    std::vector<int> remainingCapacity(characterSlots.size(), basePoolSize);
    for (int slotIndex = 0; slotIndex < remainder; ++slotIndex) {
        ++remainingCapacity[slotIndex];
    }

    // Membership is chosen globally by proximity, not by source-vector
    // index.  This prevents a nearby drone sitting unused while a much
    // farther drone is sent to the same character station.  On a live swarm
    // use its current target as the stable origin; before takeoff use home.
    struct PoolCandidate {
        float distanceSquared = 0.0f;
        int droneIndex = -1;
        int slotIndex = -1;
    };
    std::vector<PoolCandidate> candidates;
    candidates.reserve(static_cast<std::size_t>(totalDrones) * characterSlots.size());
    const Matrix transform = GetDisplayTransform();
    for (int slotIndex = 0; slotIndex < static_cast<int>(characterSlots.size()); ++slotIndex) {
        const CharacterSlot& slot = characterSlots[slotIndex];
        const float lineBaseY = static_cast<float>(displayMaxLines - 1 - slot.line) *
                                static_cast<float>(fontRows + kLineGapSpacing) * spacing;
        const Vector3 localStationCenter{
            (static_cast<float>(slot.column * glyphSlotColumns) +
             static_cast<float>(std::max(1, glyphSlotColumns - 1)) * 0.5f + 0.5f) * spacing,
            lineBaseY + static_cast<float>(fontRows) * 0.5f * spacing,
            0.0f,
        };
        const Vector3 stationCenter = Vector3Transform(localStationCenter, transform);
        for (int droneIndex = 0; droneIndex < totalDrones; ++droneIndex) {
            const Vector3 origin = isSwarmActive
                                       ? drones[droneIndex].GetTargetPosition()
                                       : drones[droneIndex].GetHomePosition();
            const Vector3 delta = Vector3Subtract(origin, stationCenter);
            candidates.push_back({Vector3DotProduct(delta, delta), droneIndex, slotIndex});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const PoolCandidate& left, const PoolCandidate& right) {
        if (left.distanceSquared != right.distanceSquared) {
            return left.distanceSquared < right.distanceSquared;
        }
        if (left.droneIndex != right.droneIndex) {
            return left.droneIndex < right.droneIndex;
        }
        return left.slotIndex < right.slotIndex;
    });

    std::vector<bool> assigned(static_cast<std::size_t>(totalDrones), false);
    for (const PoolCandidate& candidate : candidates) {
        if (assigned[candidate.droneIndex] || remainingCapacity[candidate.slotIndex] == 0) {
            continue;
        }
        characterSlots[candidate.slotIndex].droneIndices.push_back(candidate.droneIndex);
        assigned[candidate.droneIndex] = true;
        --remainingCapacity[candidate.slotIndex];
    }
#ifndef NDEBUG
    // Keep this ownership guarantee loud in debug builds. It is the rule
    // that prevents a few untouched ground drones or an accidental shared
    // pool from quietly returning when this layout evolves.
    for (const bool wasAssigned : assigned) {
        assert(wasAssigned);
    }
    for (const int capacity : remainingCapacity) {
        assert(capacity == 0);
    }
#endif
    activeDroneCount = totalDrones;
#endif
}

const message_ticker::TickerFrameCell* DroneSwarm::FindTickerFrameCell(const CharacterSlot& slot) const {
    const auto frameCell = std::find_if(
        tickerFrame.cells.begin(), tickerFrame.cells.end(), [&slot](const auto& candidate) {
            return candidate.line == slot.line && candidate.column == slot.column;
        });
    return frameCell == tickerFrame.cells.end() ? nullptr : &*frameCell;
}

Vector3 DroneSwarm::GetSlotParkingLocalPosition(
    const CharacterSlot& slot,
    const message_ticker::TickerFrameCell* frameCell,
    const int droneInSlot) const {
    // A blank/unsupported station still owns its drones, but keeps them in a
    // compact lattice directly behind that station—not in a global rear row.
    // Use the real character width when it exists so a narrow glyph cannot
    // overlap a following wider glyph's station.
    const int parkingColumns = frameCell == nullptr
                                   ? 1
                                   : std::max(1, frameCell->advanceColumns - 1);
    const int parkingColumn = droneInSlot % parkingColumns;
    const int parkingRow = (droneInSlot / parkingColumns) % std::max(1, fontRows);
    const int depthLayer = droneInSlot / (parkingColumns * std::max(1, fontRows));
    const float depthSeparation = std::max(2.0f * radius + 0.10f, spacing * 0.55f);
    const float lineBaseY = static_cast<float>(displayMaxLines - 1 - slot.line) *
                             static_cast<float>(fontRows + kLineGapSpacing) * spacing;
    const int baseColumn = frameCell == nullptr
                               ? slot.column * glyphSlotColumns
                               : frameCell->physicalColumn;
    return {
        (static_cast<float>(baseColumn + parkingColumn) + 0.5f) * spacing,
        lineBaseY + (static_cast<float>(fontRows - parkingRow) - 0.5f) * spacing,
        -depthSeparation * static_cast<float>(1 + depthLayer),
    };
}

Vector3 DroneSwarm::GetSlotStagingLocalPosition(const Vector3& targetLocal, const int droneInSlot) const {
    const float depthSeparation = std::max(2.0f * radius + 0.10f, spacing * 0.55f);
    constexpr int kLocalDepthBands = 4;
    return {
        targetLocal.x,
        targetLocal.y,
        -depthSeparation * static_cast<float>(1 + (droneInSlot % kLocalDepthBands)),
    };
}

DroneSwarm::DisplayColumnTemplate DroneSwarm::MakeBlankDisplayColumn() const {
    return {' ', droneDisplayColor, false, {}, 0, 0, 1};
}

std::vector<DroneSwarm::DisplayColumnTemplate> DroneSwarm::BuildPhysicalColumns(
    const std::span<const message_ticker::ReelCell> cells) const {
    std::vector<DisplayColumnTemplate> result;

    std::size_t nextGlyphId = 1;
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex) {
        const message_ticker::ReelCell& cell = cells[cellIndex];
        const char character = UppercaseAsciiCharacter(cell.character);
        const int advance = std::max(1, GetGlyphAdvance(character));
        const auto pixels = charPixelMap.find(character);
        const Color color = cell.hasMessageColor
                                ? Color{cell.color.r, cell.color.g, cell.color.b, cell.color.a}
                                : droneDisplayColor;

        const std::size_t glyphId = nextGlyphId++;
        for (int physicalColumn = 0; physicalColumn < advance; ++physicalColumn) {
            DisplayColumnTemplate column{
                character,
                color,
                cell.hasMessageColor,
                {},
                glyphId,
                static_cast<std::size_t>(physicalColumn),
                static_cast<std::size_t>(advance),
            };
            if (pixels != charPixelMap.end()) {
                for (const FontPixel& pixel : pixels->second) {
                    if (pixel.droneOn && pixel.colIndex == physicalColumn &&
                        pixel.rowIndex >= 0 && pixel.rowIndex < fontRows) {
                        column.litRows.push_back(pixel.rowIndex);
                    }
                }
                std::sort(column.litRows.begin(), column.litRows.end());
                column.litRows.erase(
                    std::unique(column.litRows.begin(), column.litRows.end()),
                    column.litRows.end());
            }
            result.push_back(std::move(column));
        }

        // Spaces already express the operator-selected word gap. Add the
        // one-column character gap only between adjacent visible glyphs, and
        // never after the final character.
        const bool hasNextCharacter = cellIndex + 1 < cells.size();
        const char nextCharacter = hasNextCharacter
                                       ? UppercaseAsciiCharacter(cells[cellIndex + 1].character)
                                       : ' ';
        if (hasNextCharacter && character != ' ' && nextCharacter != ' ') {
            for (int gap = 0; gap < kCharacterGapColumns; ++gap) {
                result.push_back(MakeBlankDisplayColumn());
            }
        }
    }

    if (result.empty()) {
        result.push_back(MakeBlankDisplayColumn());
    }
    return result;
}

std::vector<DroneSwarm::DisplayColumnTemplate> DroneSwarm::BuildPhysicalColumns(
    const std::string_view text,
    const Color color,
    const bool hasMessageColor) const {
    std::vector<message_ticker::ReelCell> cells;
    cells.reserve(text.size());
    const message_ticker::Rgba8 rgba{color.r, color.g, color.b, color.a};
    for (const char character : text) {
        cells.push_back({character, rgba, hasMessageColor});
    }
    return BuildPhysicalColumns(std::span<const message_ticker::ReelCell>(cells));
}

std::vector<std::vector<DroneSwarm::DisplayColumnTemplate>> DroneSwarm::BuildMessageLaneStreams(
    const message_ticker::TickerBuildConfig& config) const {
    const int lineCount = std::max(1, displayMaxLines);
    std::vector<std::vector<DisplayColumnTemplate>> lanes(static_cast<std::size_t>(lineCount));
    if (messages.empty()) {
        for (auto& lane : lanes) {
            lane.push_back(MakeBlankDisplayColumn());
        }
        return lanes;
    }

    const message_ticker::TickerSelection& selection = config.selection;
    const std::size_t gapCharacters = std::max<std::size_t>(1, config.gapCharacters);
    const bool includeAuthorNames = config.showAuthorNames;
    const std::vector<message_ticker::MessageRef> selected =
        message_ticker::SelectMessagesForTicker(messages, selection);
    std::size_t messageIndex = 0;
    for (const message_ticker::MessageRef reference : selected) {
        const message_ticker::ChatMessage& message = reference.get();
        const auto user = std::find_if(users.begin(), users.end(), [id = message.authorId](const auto& profile) {
            return profile.id == id;
        });
        const Color color = user == users.end()
                                ? droneDisplayColor
                                : Color{user->color.r, user->color.g, user->color.b, user->color.a};
        const bool hasColor = user != users.end();
        std::string text = message.text;
        if (includeAuthorNames) {
            const std::string name = user == users.end() ? "UNKNOWN" : UppercaseAscii(user->displayName);
            text = name + ": " + text;
        }
        std::vector<DisplayColumnTemplate>& lane = lanes[messageIndex % lanes.size()];
        std::vector<DisplayColumnTemplate> messageColumns = BuildPhysicalColumns(text, color, hasColor);
        lane.insert(lane.end(), messageColumns.begin(), messageColumns.end());
        lane.insert(
            lane.end(),
            gapCharacters * static_cast<std::size_t>(std::max(1, wordGapColumns)),
            MakeBlankDisplayColumn());
        ++messageIndex;
    }

    const std::size_t minimumLaneLength =
        static_cast<std::size_t>(std::max(1, tickerColumnCount)) + 1;
    for (auto& lane : lanes) {
        if (lane.empty()) {
            lane.push_back(MakeBlankDisplayColumn());
        }
        // Each lane is an independent circular ticker. Pad only with blank
        // physical columns so a short message cannot wrap and duplicate in
        // that same line's viewport.
        if (lane.size() < minimumLaneLength) {
            lane.resize(minimumLaneLength, MakeBlankDisplayColumn());
        }
    }
    return lanes;
}

std::optional<std::vector<std::size_t>> DroneSwarm::FindContinuationCursorsAfterMessage(
    const message_ticker::TickerBuildConfig& config,
    const std::vector<std::vector<DisplayColumnTemplate>>& streams,
    const message_ticker::MessageId messageId) const {
    if (streams.empty()) {
        return std::nullopt;
    }

    // BuildMessageLaneStreams assigns whole messages round-robin to physical
    // lanes. Repeat that small amount of bookkeeping here so the just-sent
    // draft resumes at its following message gap, not at its first column.
    std::vector<std::size_t> laneOffsets(streams.size(), 0);
    std::vector<std::size_t> cursors(streams.size(), 0);
    const std::vector<message_ticker::MessageRef> selected =
        message_ticker::SelectMessagesForTicker(messages, config.selection);
    const std::size_t gapColumns =
        std::max<std::size_t>(1, config.gapCharacters) *
        static_cast<std::size_t>(std::max(1, wordGapColumns));

    for (std::size_t messageIndex = 0; messageIndex < selected.size(); ++messageIndex) {
        const message_ticker::ChatMessage& message = selected[messageIndex].get();
        const std::size_t laneIndex = messageIndex % streams.size();
        const auto user = std::find_if(users.begin(), users.end(), [id = message.authorId](const auto& profile) {
            return profile.id == id;
        });
        std::string text = message.text;
        if (config.showAuthorNames) {
            const std::string name = user == users.end() ? "UNKNOWN" : UppercaseAscii(user->displayName);
            text = name + ": " + text;
        }
        const Color color = user == users.end()
                                ? droneDisplayColor
                                : Color{user->color.r, user->color.g, user->color.b, user->color.a};
        const std::size_t messageColumns =
            BuildPhysicalColumns(text, color, user != users.end()).size();

        if (message.id == messageId) {
            // Leave the source positioned at the first configured blank
            // after the submitted message. If it is the only message, the
            // normal blank padding also remains before the ring can repeat.
            cursors[laneIndex] = laneOffsets[laneIndex] + messageColumns;
            if (!streams[laneIndex].empty()) {
                cursors[laneIndex] %= streams[laneIndex].size();
            }
            return cursors;
        }
        laneOffsets[laneIndex] += messageColumns + gapColumns;
    }
    return std::nullopt;
}

void DroneSwarm::InitializeQueueLanes(
    const std::vector<std::vector<DisplayColumnTemplate>>* const sources) {
    static_cast<void>(sources);
    const int lineCount = std::max(1, displayMaxLines);
    const int rowCount = std::max(1, fontRows);
    queueLanes.assign(static_cast<std::size_t>(lineCount), {});
    for (QueueLane& lane : queueLanes) {
        lane.dronesByRow.resize(static_cast<std::size_t>(rowCount));
    }

    const int basePerLane = static_cast<int>(drones.size()) / lineCount;
    const int laneRemainder = static_cast<int>(drones.size()) % lineCount;
    int nextDrone = 0;
    for (int line = 0; line < lineCount; ++line) {
        const int laneDroneCount = basePerLane + (line < laneRemainder ? 1 : 0);
        QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
        const std::vector<int> rowAllocation = AllocateQueueRows(laneDroneCount, rowCount, line);

        // Fill in top-to-bottom passes.  The front of every row is therefore
        // still the first physical waiting column, with extra capacity simply
        // extending the high-demand rows farther back.  This keeps the seven
        // row queues visually orderly while giving rows 1/4/7 their intended
        // larger reserves.
        std::vector<int> assignedByRow(static_cast<std::size_t>(rowCount), 0);
        for (int assignedInLane = 0;
             assignedInLane < laneDroneCount && nextDrone < static_cast<int>(drones.size());) {
            bool assignedThisPass = false;
            for (int row = 0; row < rowCount && assignedInLane < laneDroneCount; ++row) {
                if (assignedByRow[static_cast<std::size_t>(row)] >=
                    rowAllocation[static_cast<std::size_t>(row)]) {
                    continue;
                }
                lane.dronesByRow[static_cast<std::size_t>(row)].push_back({nextDrone});
                ++assignedByRow[static_cast<std::size_t>(row)];
                ++assignedInLane;
                ++nextDrone;
                assignedThisPass = true;
            }
            assert(assignedThisPass);
        }
    }
}

std::size_t DroneSwarm::GetLaneQueueDroneCount(const int line) const {
    if (line < 0 || line >= static_cast<int>(queueLanes.size())) {
        return 0;
    }
    std::size_t count = 0;
    for (const auto& row : queueLanes[static_cast<std::size_t>(line)].dronesByRow) {
        count += row.size();
    }
    return count;
}

int DroneSwarm::GetQueuedDroneCountForLineRow(const int line, const int row) const {
    if (line < 0 || line >= static_cast<int>(queueLanes.size())) {
        return 0;
    }
    const QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
    if (row < 0 || row >= static_cast<int>(lane.dronesByRow.size())) {
        return 0;
    }
    return static_cast<int>(lane.dronesByRow[static_cast<std::size_t>(row)].size());
}

std::size_t DroneSwarm::GetTotalQueuedDroneCount() const {
    std::size_t count = 0;
    for (int line = 0; line < static_cast<int>(queueLanes.size()); ++line) {
        count += GetLaneQueueDroneCount(line);
    }
    return count;
}

bool DroneSwarm::CanReserveGlyphInLane(
    const std::vector<DisplayColumnTemplate>& source,
    const std::size_t sourceIndex,
    const int line) const {
    if (source.empty() || line < 0 || line >= static_cast<int>(queueLanes.size())) {
        return false;
    }
    const DisplayColumnTemplate& first = source[sourceIndex % source.size()];
    if (first.glyphId == 0) {
        return true;
    }

    std::vector<std::size_t> requiredByRow(static_cast<std::size_t>(std::max(1, fontRows)), 0);
    for (std::size_t offset = 0; offset < source.size(); ++offset) {
        const DisplayColumnTemplate& candidate = source[(sourceIndex + offset) % source.size()];
        if (candidate.glyphId != first.glyphId) {
            break;
        }
        for (const int row : candidate.litRows) {
            if (row >= 0 && row < static_cast<int>(requiredByRow.size())) {
                ++requiredByRow[static_cast<std::size_t>(row)];
            }
        }
    }

    const QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
    for (std::size_t row = 0; row < requiredByRow.size(); ++row) {
        if (row >= lane.dronesByRow.size() || lane.dronesByRow[row].size() < requiredByRow[row]) {
            return false;
        }
    }
    return true;
}

DroneSwarm::ActiveDisplayColumn DroneSwarm::TakeQueueColumn(
    const DisplayColumnTemplate& source,
    const int line) {
    ActiveDisplayColumn active;
    active.source = source;
    active.dronesByRow.assign(static_cast<std::size_t>(std::max(1, fontRows)), -1);
    active.enteredFromQueue = false;

    if (line < 0 || line >= static_cast<int>(queueLanes.size())) {
        return active;
    }

    QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
    // Admit an entire column only when every row can supply its own drone.
    // This preserves a seven-row lane's calm, straight-in arrival geometry.
    for (const int row : source.litRows) {
        if (row < 0 || row >= static_cast<int>(active.dronesByRow.size()) ||
            row >= static_cast<int>(lane.dronesByRow.size()) ||
            lane.dronesByRow[static_cast<std::size_t>(row)].empty()) {
            return active;
        }
    }

    for (const int row : source.litRows) {
        QueueDrone queued = lane.dronesByRow[static_cast<std::size_t>(row)].front();
        lane.dronesByRow[static_cast<std::size_t>(row)].pop_front();
        active.dronesByRow[static_cast<std::size_t>(row)] = queued.droneIndex;
        active.enteredFromQueue = true;
    }
    return active;
}

std::size_t DroneSwarm::GetReservedGlyphDroneCount() const {
    // Admissions are now isolated by line, so another lane can never spend
    // drones reserved for the glyph currently entering this lane.
    return 0;
}

DroneSwarm::ActiveDisplayColumn DroneSwarm::TakeIncomingDisplayColumn(
    const std::vector<DisplayColumnTemplate>& source,
    const std::size_t sourceIndex,
    const int line) {
    if (source.empty()) {
        return TakeQueueColumn(MakeBlankDisplayColumn(), std::max(0, line));
    }

    const DisplayColumnTemplate& column = source[sourceIndex % source.size()];
    if (line < 0) {
        return TakeQueueColumn(column, 0);
    }
    if (pendingGlyphAdmissions.size() <= static_cast<std::size_t>(line)) {
        pendingGlyphAdmissions.resize(static_cast<std::size_t>(line + 1));
    }
    PendingGlyphAdmission& admission = pendingGlyphAdmissions[static_cast<std::size_t>(line)];

    const bool continuesPending = admission.remainingColumns != 0 &&
                                  admission.glyphId == column.glyphId;
    if (!continuesPending) {
        admission = {};

        // Find the still-to-enter suffix of this glyph.  At a normal glyph
        // boundary that is the complete glyph; at a viewport/cycle boundary
        // it is the visible suffix, which is the only part that can still
        // enter from this point onward.
        std::size_t remainingColumns = 0;
        std::size_t remainingDemand = 0;
        if (column.glyphId != 0) {
            for (std::size_t offset = 0; offset < source.size(); ++offset) {
                const DisplayColumnTemplate& candidate = source[(sourceIndex + offset) % source.size()];
                if (candidate.glyphId != column.glyphId) {
                    break;
                }
                ++remainingColumns;
                remainingDemand += candidate.litRows.size();
            }
        }

        admission = {
            column.glyphId,
            remainingDemand,
            std::max<std::size_t>(1, remainingColumns),
            column.glyphId == 0 ? 0 : nextDisplayGlyphInstanceId++,
            CanReserveGlyphInLane(source, sourceIndex, line),
        };
    }

    ActiveDisplayColumn active;
    if (admission.admitted) {
        active = TakeQueueColumn(column, line);
        active.glyphInstanceId = admission.glyphInstanceId;
        // Admission reserved the whole remaining glyph before other lines
        // could spend those drones.  A debug assertion keeps a malformed CSV
        // from silently turning an admitted glyph into a partial one.
#ifndef NDEBUG
        assert(column.litRows.size() <= admission.remainingDrones);
#endif
        admission.remainingDrones -= std::min(admission.remainingDrones, column.litRows.size());
    } else {
        active = TakeQueueColumn(MakeBlankDisplayColumn(), line);
        active.source = column;
    }

    if (admission.remainingColumns > 0) {
        --admission.remainingColumns;
    }
    if (admission.remainingColumns == 0) {
        admission = {};
    }
    return active;
}

void DroneSwarm::ReleaseActiveDisplayColumnsToQueue() {
    const int columnsPerLine = std::max(1, tickerColumnCount);
    for (std::size_t displayIndex = 0; displayIndex < activeDisplayColumns.size(); ++displayIndex) {
        const int line = static_cast<int>(displayIndex / static_cast<std::size_t>(columnsPerLine));
        if (line < 0 || line >= static_cast<int>(queueLanes.size())) {
            continue;
        }
        QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
        const ActiveDisplayColumn& active = activeDisplayColumns[displayIndex];
        for (int row = 0; row < static_cast<int>(active.dronesByRow.size()); ++row) {
            const int droneIndex = active.dronesByRow[static_cast<std::size_t>(row)];
            if (droneIndex < 0 || row >= static_cast<int>(lane.dronesByRow.size())) {
                continue;
            }
            lane.dronesByRow[static_cast<std::size_t>(row)].push_back({droneIndex});
        }
    }
    activeDisplayColumns.clear();
    pendingGlyphAdmissions.clear();
}

void DroneSwarm::SeedQueueDisplay(
    const std::vector<DisplayColumnTemplate>& source,
    const bool repeatSource,
    const std::size_t firstSourceColumn,
    const bool preserveQueueOrder) {
    const int lineCount = std::max(1, displayMaxLines);
    std::vector<std::vector<DisplayColumnTemplate>> laneSources(
        static_cast<std::size_t>(lineCount),
        std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
    // This compatibility entry point must not duplicate text in every line.
    // The normal loop path supplies a distinct source for each line below.
    laneSources.front() = source.empty()
                              ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                              : source;
    std::vector<std::size_t> cursors(static_cast<std::size_t>(lineCount), 0);
    cursors.front() = firstSourceColumn;
    SeedQueueDisplayLanes(laneSources, repeatSource, cursors, preserveQueueOrder);
}

void DroneSwarm::SeedQueueDisplayLanes(
    const std::vector<std::vector<DisplayColumnTemplate>>& sources,
    const bool repeatSource,
    const std::vector<std::size_t>& firstSourceColumns,
    const bool preserveQueueOrder) {
    const int columnsPerLine = std::max(1, tickerColumnCount);
    const int lineCount = std::max(1, displayMaxLines);
    const std::size_t visibleCount = static_cast<std::size_t>(columnsPerLine) * lineCount;
    if (!preserveQueueOrder || queueLanes.size() != static_cast<std::size_t>(lineCount)) {
        InitializeQueueLanes(&sources);
    }

    activeDisplayColumns.clear();
    activeDisplayColumns.reserve(visibleCount);
    pendingGlyphAdmissions.assign(static_cast<std::size_t>(lineCount), {});
    nextLoopColumnsByLine.assign(static_cast<std::size_t>(lineCount), 0);

    for (int line = 0; line < lineCount; ++line) {
        const std::vector<DisplayColumnTemplate> blankSource{MakeBlankDisplayColumn()};
        const std::vector<DisplayColumnTemplate>& source =
            line < static_cast<int>(sources.size()) && !sources[static_cast<std::size_t>(line)].empty()
                ? sources[static_cast<std::size_t>(line)]
                : blankSource;
        const std::size_t first = line < static_cast<int>(firstSourceColumns.size())
                                      ? firstSourceColumns[static_cast<std::size_t>(line)]
                                      : 0;
        for (int column = 0; column < columnsPerLine; ++column) {
            const std::size_t offset = static_cast<std::size_t>(column);
            if (!repeatSource && (first >= source.size() || offset >= source.size() - first)) {
                activeDisplayColumns.push_back(TakeQueueColumn(MakeBlankDisplayColumn(), line));
                continue;
            }
            const std::size_t sourceIndex = repeatSource
                                                ? (first + offset) % source.size()
                                                : first + offset;
            activeDisplayColumns.push_back(TakeIncomingDisplayColumn(source, sourceIndex, line));
        }
        nextLoopColumnsByLine[static_cast<std::size_t>(line)] = repeatSource
            ? (first + static_cast<std::size_t>(columnsPerLine)) % source.size()
            : std::min(first + static_cast<std::size_t>(columnsPerLine), source.size());
    }
    nextLoopColumn = nextLoopColumnsByLine.empty() ? 0 : nextLoopColumnsByLine.front();
    queueDisplayInitialized = true;
    RefreshTickerFrame();
}

bool DroneSwarm::AdvanceDisplayLane(
    const std::vector<DisplayColumnTemplate>& source,
    std::size_t& sourceCursor,
    const int line,
    const std::size_t columns,
    const bool consumeDraftHandoff,
    const bool repeatSource) {
    if (source.empty() || columns == 0 || line < 0 || line >= std::max(1, displayMaxLines)) {
        return false;
    }
    const int columnsPerLine = std::max(1, tickerColumnCount);
    const std::size_t visibleCount =
        static_cast<std::size_t>(columnsPerLine) * static_cast<std::size_t>(std::max(1, displayMaxLines));
    if (activeDisplayColumns.size() != visibleCount || line >= static_cast<int>(queueLanes.size())) {
        return false;
    }

    bool movedAny = false;
    const std::size_t lineStart = static_cast<std::size_t>(line) * columnsPerLine;
    for (std::size_t tick = 0; tick < columns; ++tick) {
        if (!repeatSource && sourceCursor >= source.size()) {
            break;
        }

        const ActiveDisplayColumn& outgoing = activeDisplayColumns[lineStart];
        QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
        for (int row = 0; row < static_cast<int>(outgoing.dronesByRow.size()); ++row) {
            const int droneIndex = outgoing.dronesByRow[static_cast<std::size_t>(row)];
            if (droneIndex < 0 || row >= static_cast<int>(lane.dronesByRow.size())) {
                continue;
            }
            lane.dronesByRow[static_cast<std::size_t>(row)].push_back({droneIndex});
        }

        for (int column = 0; column + 1 < columnsPerLine; ++column) {
            ActiveDisplayColumn moved = std::move(activeDisplayColumns[lineStart + column + 1]);
            activeDisplayColumns[lineStart + column] = std::move(moved);
        }
        const std::size_t incomingIndex = repeatSource ? sourceCursor % source.size() : sourceCursor;
        ++sourceCursor;
        if (repeatSource) {
            sourceCursor %= source.size();
        }
        activeDisplayColumns[lineStart + static_cast<std::size_t>(columnsPerLine - 1)] =
            TakeIncomingDisplayColumn(source, incomingIndex, line);
        movedAny = true;

        if (consumeDraftHandoff && handoffColumnsRemaining != 0) {
            --handoffColumnsRemaining;
            if (handoffColumnsRemaining == 0 && !deferredLoopColumnStreamsByLine.empty()) {
                loopColumnStreamsByLine = std::move(deferredLoopColumnStreamsByLine);
                deferredLoopColumnStreamsByLine.clear();
                nextLoopColumnsByLine = deferredLoopNextColumnsByLine.empty()
                                            ? std::vector<std::size_t>(loopColumnStreamsByLine.size(), 0)
                                            : std::move(deferredLoopNextColumnsByLine);
                deferredLoopNextColumnsByLine.clear();
                loopColumnStream = loopColumnStreamsByLine.empty()
                                       ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                                       : loopColumnStreamsByLine.front();
                deferredLoopColumnStream.clear();
                nextLoopColumn = nextLoopColumnsByLine.empty() ? 0 : nextLoopColumnsByLine.front();
                pendingGlyphAdmissions.assign(static_cast<std::size_t>(std::max(1, displayMaxLines)), {});
            }
        }
    }
    return movedAny;
}

bool DroneSwarm::AdvanceDisplayLanes(
    const std::vector<std::vector<DisplayColumnTemplate>>& sources,
    std::vector<std::size_t>& sourceCursors,
    const std::size_t columns,
    const bool consumeDraftHandoff,
    const bool repeatSource) {
    const int lineCount = std::max(1, displayMaxLines);
    if (columns == 0 || activeDisplayColumns.size() !=
                            static_cast<std::size_t>(std::max(1, tickerColumnCount)) * lineCount) {
        return false;
    }
    sourceCursors.resize(static_cast<std::size_t>(lineCount), 0);
    bool movedAny = false;
    for (std::size_t tick = 0; tick < columns; ++tick) {
        bool movedThisStep = false;
        for (int line = 0; line < lineCount; ++line) {
            const std::vector<DisplayColumnTemplate> blankSource{MakeBlankDisplayColumn()};
            const std::vector<DisplayColumnTemplate>& source =
                line < static_cast<int>(sources.size()) && !sources[static_cast<std::size_t>(line)].empty()
                    ? sources[static_cast<std::size_t>(line)]
                    : blankSource;
            movedThisStep |= AdvanceDisplayLane(
                source, sourceCursors[static_cast<std::size_t>(line)], line, 1, false, repeatSource);
        }
        if (!movedThisStep) {
            break;
        }
        movedAny = true;
        if (consumeDraftHandoff && handoffColumnsRemaining != 0) {
            --handoffColumnsRemaining;
            if (handoffColumnsRemaining == 0 && !deferredLoopColumnStreamsByLine.empty()) {
                loopColumnStreamsByLine = std::move(deferredLoopColumnStreamsByLine);
                deferredLoopColumnStreamsByLine.clear();
                sourceCursors = deferredLoopNextColumnsByLine.empty()
                                    ? std::vector<std::size_t>(loopColumnStreamsByLine.size(), 0)
                                    : std::move(deferredLoopNextColumnsByLine);
                deferredLoopNextColumnsByLine.clear();
                loopColumnStream = loopColumnStreamsByLine.empty()
                                       ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                                       : loopColumnStreamsByLine.front();
                deferredLoopColumnStream.clear();
                nextLoopColumn = sourceCursors.empty() ? 0 : sourceCursors.front();
                pendingGlyphAdmissions.assign(static_cast<std::size_t>(lineCount), {});
            }
        }
    }
    nextLoopColumn = sourceCursors.empty() ? 0 : sourceCursors.front();
    return movedAny;
}

bool DroneSwarm::AdvanceDisplayColumns(
    const std::vector<DisplayColumnTemplate>& source,
    std::size_t& sourceCursor,
    const std::size_t columns,
    const bool consumeDraftHandoff,
    const bool repeatSource) {
    // Live typing belongs to one predictable lane (the lowest visual line).
    // It never spills upward into a second message lane.
    return AdvanceDisplayLane(
        source,
        sourceCursor,
        std::max(0, displayMaxLines - 1),
        columns,
        consumeDraftHandoff,
        repeatSource);
}

Vector3 DroneSwarm::GetQueueLocalPosition(
    const int line,
    const int row,
    const std::size_t queueIndex) const {
    const float depth = std::max(4.0f * radius + 0.20f, spacing * 2.0f);
    const float lineBaseY = static_cast<float>(std::max(1, displayMaxLines) - 1 - line) *
                            static_cast<float>(fontRows + kLineGapSpacing) * spacing;

    // `queueIndex` is the drone's live position in its own row FIFO. The
    // head is directly behind the right edge; after it is used, only that row
    // advances one place and the returning drone later joins its tail.
    return {
        (static_cast<float>(displayMaxWidth) - 0.5f - static_cast<float>(queueIndex)) * spacing,
        lineBaseY +
            (static_cast<float>(fontRows - std::clamp(row, 0, std::max(0, fontRows - 1))) - 0.5f) * spacing,
        -depth,
    };
}

Vector3 DroneSwarm::GetDisplayColumnLocalPosition(
    const int line,
    const int column,
    const int row) const {
    const float lineBaseY = static_cast<float>(std::max(1, displayMaxLines) - 1 - line) *
                            static_cast<float>(fontRows + kLineGapSpacing) * spacing;
    return {
        (static_cast<float>(column) + 0.5f - displayScrollPhase) * spacing,
        lineBaseY + (static_cast<float>(fontRows - row) - 0.5f) * spacing,
        0.0f,
    };
}

Vector3 DroneSwarm::GetDisplayColumnStagingLocalPosition(
    const int line,
    const int column,
    const int row) const {
    Vector3 staging = GetDisplayColumnLocalPosition(line, column, row);
    // Queue, staging, and display are separated by whole spacing units. The
    // incoming drone therefore approaches its matching row through a clear
    // lane instead of skimming a waiting drone behind the character.
    staging.z = -std::max(3.0f * radius + 0.15f, spacing);
    return staging;
}

void DroneSwarm::AssignQueueDisplayTargets(const Matrix& transform) {
    activeDroneCount = static_cast<int>(drones.size());
    std::vector<bool> assigned(drones.size(), false);

    for (Drone& drone : drones) {
        drone.SetCharID(-1);
        drone.SetCharacterSlotId(-1);
        drone.SetDisplayCell(true);
        drone.SetDisplayVisible(false);
        drone.SetDisplayColor(droneColor);
    }

    const int columnsPerLine = std::max(1, tickerColumnCount);
    const Vector3 worldOrigin = Vector3Transform({0.0f, 0.0f, 0.0f}, transform);
    const Vector3 scrollVelocity = Vector3Subtract(
        Vector3Transform(
            {-spacing * std::max(0.0f, displayScrollColumnsPerSecond), 0.0f, 0.0f},
            transform),
        worldOrigin);
    for (int line = 0; line < std::max(1, displayMaxLines); ++line) {
        for (int column = 0; column < columnsPerLine; ++column) {
            const std::size_t displayIndex =
                static_cast<std::size_t>(line) * columnsPerLine + column;
            if (displayIndex >= activeDisplayColumns.size()) {
                continue;
            }
            ActiveDisplayColumn& active = activeDisplayColumns[displayIndex];
            const int columnId = line * columnsPerLine + column;
            const Color color = active.source.hasMessageColor ? active.source.color : droneDisplayColor;
            const bool beginIngress = active.enteredFromQueue && !active.ingressPathAssigned;
            bool ingressStillFlying = false;
            if (active.enteredFromQueue && !beginIngress) {
                for (const int candidateIndex : active.dronesByRow) {
                    if (candidateIndex >= 0 && candidateIndex < static_cast<int>(drones.size()) &&
                        !drones[candidateIndex].HasCompletedFlightIngress()) {
                        ingressStillFlying = true;
                        break;
                    }
                }
            }

            for (int row = 0; row < static_cast<int>(active.dronesByRow.size()); ++row) {
                const int droneIndex = active.dronesByRow[static_cast<std::size_t>(row)];
                if (droneIndex < 0 || droneIndex >= static_cast<int>(drones.size())) {
                    continue;
                }
#ifndef NDEBUG
                assert(!assigned[static_cast<std::size_t>(droneIndex)]);
#endif
                assigned[static_cast<std::size_t>(droneIndex)] = true;
                Drone& drone = drones[droneIndex];
                drone.SetCharacterSlotId(columnId);
                drone.SetCharID(columnId);
                drone.SetDisplayVisible(true);
                drone.SetDisplayColor(color);

                const Vector3 target = Vector3Transform(
                    GetDisplayColumnLocalPosition(line, column, row), transform);
                if (isSwarmActive) {
                    if (beginIngress) {
                        drone.SetFlightPath(
                            target,
                            Vector3Transform(
                                GetDisplayColumnStagingLocalPosition(line, column, row), transform));
                    } else if (active.enteredFromQueue && ingressStillFlying) {
                        // Keep the route's rear transit and staging legs;
                        // only its final display point follows the scrolling
                        // screen. This avoids the old mid-flight diagonal cut.
                        drone.SetFlightFinalTarget(target);
                    } else {
                        drone.SetContinuousTargetPosition(target, scrollVelocity);
                    }
                } else {
                    drone.SetTargetPosition(drone.GetHomePosition());
                }
            }
            if (isSwarmActive && beginIngress) {
                active.ingressPathAssigned = true;
            } else if (isSwarmActive && active.enteredFromQueue && !beginIngress &&
                       !ingressStillFlying) {
                active.enteredFromQueue = false;
            }
        }
    }

    for (int line = 0; line < static_cast<int>(queueLanes.size()); ++line) {
        const QueueLane& lane = queueLanes[static_cast<std::size_t>(line)];
        for (int row = 0; row < static_cast<int>(lane.dronesByRow.size()); ++row) {
            const auto& waitingRow = lane.dronesByRow[static_cast<std::size_t>(row)];
            for (std::size_t queueIndex = 0; queueIndex < waitingRow.size(); ++queueIndex) {
                const QueueDrone& queued = waitingRow[queueIndex];
                const int droneIndex = queued.droneIndex;
                if (droneIndex < 0 || droneIndex >= static_cast<int>(drones.size())) {
                    continue;
                }
#ifndef NDEBUG
                assert(!assigned[static_cast<std::size_t>(droneIndex)]);
#endif
                assigned[static_cast<std::size_t>(droneIndex)] = true;
                Drone& drone = drones[droneIndex];
                drone.SetCharacterSlotId(-1);
                drone.SetCharID(-1);
                drone.SetDisplayVisible(false);
                drone.SetDisplayColor(droneColor);
                if (isSwarmActive) {
                    drone.SetTargetPosition(Vector3Transform(
                        GetQueueLocalPosition(line, row, queueIndex), transform));
                } else {
                    drone.SetTargetPosition(drone.GetHomePosition());
                }
            }
        }
    }

    // A malformed source must never strand a drone at an obsolete target.
    for (int droneIndex = 0; droneIndex < static_cast<int>(drones.size()); ++droneIndex) {
        if (assigned[static_cast<std::size_t>(droneIndex)]) {
            continue;
        }
        assigned[static_cast<std::size_t>(droneIndex)] = true;
        Drone& drone = drones[droneIndex];
        drone.SetDisplayCell(false);
        drone.SetDisplayVisible(false);
        drone.SetCharID(-1);
        drone.SetCharacterSlotId(-1);
        drone.SetDisplayColor(droneColor);
        drone.SetTargetPosition(drone.GetHomePosition());
    }
#ifndef NDEBUG
    for (const bool isAssigned : assigned) {
        assert(isAssigned);
    }
#endif
}

void DroneSwarm::RefreshTickerFrame() {
    // The former ImGui frame represented one whole character per station.
    // The real display now advances native CSV columns, so exposing that old
    // character grid would be misleading.  Keep an empty compatibility view
    // while the panel reports the physical-column queue directly.
    tickerFrame = {};
    tickerFrame.columnCount = std::max(1, tickerColumnCount);
    tickerFrame.lineCount = std::max(1, displayMaxLines);
    return;

// Retired character-station ImGui frame builder.
#if 0
    tickerFrame = {};
    tickerFrame.columnCount = std::max(1, tickerColumnCount);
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
        if (showUserNamesInDisplay) {
            const std::string name = user == users.end() ? "UNKNOWN" : UppercaseAscii(user->displayName);
            draftText = name + ": ";
        }
        draftText += UppercaseAscii(displayText);
        if (user != users.end()) {
            draftColor = user->color;
        }
    }

    // A pool is a complete character station. When the available drone count
    // cannot fill a rectangular requested grid, use every real station in a
    // stable visual order and leave the unsupported screen position blank in
    // both the 3-D display and ImGui. That is far preferable to showing a
    // partial glyph or silently borrowing drones from another station.
    std::vector<const CharacterSlot*> orderedSlots;
    orderedSlots.reserve(characterSlots.size());
    for (const CharacterSlot& slot : characterSlots) {
        orderedSlots.push_back(&slot);
    }
    std::sort(orderedSlots.begin(), orderedSlots.end(), [](const CharacterSlot* left, const CharacterSlot* right) {
        if (left->line != right->line) {
            return left->line < right->line;
        }
        return left->column < right->column;
    });

    const int typingLine = tickerFrame.lineCount - 1;
    std::vector<int> physicalColumnCursor(static_cast<std::size_t>(tickerFrame.lineCount), 0);
    const auto appendPackedFrameCell = [this, &physicalColumnCursor](
                                           const CharacterSlot& slot,
                                           const message_ticker::ReelCell& cell,
                                           const bool isTypingPreview) {
        const int advance = GetGlyphAdvance(cell.character);
        int& physicalColumn = physicalColumnCursor[static_cast<std::size_t>(slot.line)];
        tickerFrame.cells.push_back({
            cell,
            slot.line,
            slot.column,
            physicalColumn,
            advance,
            isTypingPreview,
        });
        physicalColumn += advance;
    };

    std::size_t reelIndex = 0;
    for (const CharacterSlot* slot : orderedSlots) {
        if (!draftText.empty() && slot->line == typingLine) {
            continue;
        }
        if (!tickerDrivesDisplay || tickerCells.empty()) {
            break;
        }
        const message_ticker::ReelCell& cell = tickerCells[(tickerOffset + reelIndex++) % tickerCells.size()];
        appendPackedFrameCell(*slot, cell, false);
    }

    if (draftText.empty()) {
        return;
    }

    std::vector<const CharacterSlot*> typingSlots;
    for (const CharacterSlot* slot : orderedSlots) {
        if (slot->line == typingLine) {
            typingSlots.push_back(slot);
        }
    }
    const std::size_t first = draftText.size() > typingSlots.size()
                                  ? draftText.size() - typingSlots.size()
                                  : 0;
    std::size_t slotIndex = 0;
    for (std::size_t index = first; index < draftText.size() && slotIndex < typingSlots.size(); ++index, ++slotIndex) {
        const char character = draftText[index];
        const CharacterSlot& slot = *typingSlots[slotIndex];
        appendPackedFrameCell(slot, {character, draftColor, true}, true);
    }
#endif
}

void DroneSwarm::AssignTickerDroneTargets(const Matrix& transform) {
    if (!queueDisplayInitialized) {
        if (queuePlaybackMode == QueuePlaybackMode::Typing && !typingColumnStream.empty()) {
            const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
            SeedQueueDisplay(blanks, true, 0);
            std::size_t replayCursor = 0;
            const std::size_t replayCount = std::min(nextTypingColumn, typingColumnStream.size());
            AdvanceDisplayColumns(typingColumnStream, replayCursor, replayCount, false, false);
            nextTypingColumn = replayCount;
        } else if (!loopColumnStreamsByLine.empty()) {
            SeedQueueDisplayLanes(loopColumnStreamsByLine, true, nextLoopColumnsByLine);
        } else if (!loopColumnStream.empty()) {
            SeedQueueDisplay(loopColumnStream, true, nextLoopColumn);
        } else {
            const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
            SeedQueueDisplay(blanks, true, 0);
        }
    }
    AssignQueueDisplayTargets(transform);
    return;

// Retired permanent character-pool target assignment.  The active renderer
// above owns every drone through the shared seven-high FIFO queue instead.
#if 0
    RefreshTickerFrame();
    activeDroneCount = static_cast<int>(drones.size());

    // Clear stale presentation metadata first. Every live slot below claims
    // the actual drones it owns, and a defensive final pass returns any
    // unowned drone to a neutral state instead of leaving an old character
    // target behind after a layout change.
    std::vector<bool> ownedBySlot(drones.size(), false);
    for (Drone& drone : drones) {
        drone.SetCharID(-1);
        drone.SetCharacterSlotId(-1);
        drone.SetDisplayCell(false);
        drone.SetDisplayVisible(false);
        drone.SetDisplayColor(droneColor);
    }

    int characterId = 0;
    for (const CharacterSlot& slot : characterSlots) {
        const message_ticker::TickerFrameCell* frameCell = FindTickerFrameCell(slot);
        const char character = frameCell == nullptr ? ' ' : UppercaseAsciiCharacter(frameCell->cell.character);
        const auto pixels = charPixelMap.find(character);

        bool formedGlyph = false;
        if (frameCell != nullptr && pixels != charPixelMap.end()) {
            std::vector<const FontPixel*> litPixels;
            int glyphColumns = 1;
            for (const FontPixel& pixel : pixels->second) {
                glyphColumns = std::max(glyphColumns, pixel.colIndex + 1);
                if (pixel.droneOn) {
                    litPixels.push_back(&pixel);
                }
            }

            if (!litPixels.empty() && litPixels.size() <= slot.droneIndices.size()) {
                const Color color = frameCell->cell.hasMessageColor
                                        ? Color{
                                              frameCell->cell.color.r,
                                              frameCell->cell.color.g,
                                              frameCell->cell.color.b,
                                              frameCell->cell.color.a,
                                          }
                                        : droneDisplayColor;
                const float lineBaseY = static_cast<float>(displayMaxLines - 1 - slot.line) *
                                         static_cast<float>(fontRows + kLineGapSpacing) * spacing;

                struct LocalTarget {
                    Vector3 position{};
                    bool isLedPixel = false;
                };
                std::vector<LocalTarget> targets;
                targets.reserve(slot.droneIndices.size());

                // The front plane contains exactly the CSV's lit pixels.
                // These are the only drones that receive the LED/message
                // color after the whole character formation has settled.
                for (const FontPixel* pixel : litPixels) {
                    targets.push_back({
                        {
                            (static_cast<float>(frameCell->physicalColumn + pixel->colIndex) + 0.5f) * spacing,
                            lineBaseY + (static_cast<float>(fontRows - pixel->rowIndex) - 0.5f) * spacing,
                            0.0f,
                        },
                        true,
                    });
                }

                // Extra members remain within their own character footprint
                // as a shallow, spread-out backing lattice. It avoids both
                // the old unused rear cluster and tall vertical stacks: the
                // lattice fills the glyph's X/Y cells before a second shallow
                // depth layer is needed.
                std::vector<Vector3> supportCells;
                supportCells.reserve(static_cast<std::size_t>(glyphColumns) * std::max(1, fontRows));
                for (int row = 0; row < std::max(1, fontRows); ++row) {
                    for (int column = 0; column < glyphColumns; ++column) {
                        supportCells.push_back({
                            (static_cast<float>(frameCell->physicalColumn + column) + 0.5f) * spacing,
                            lineBaseY + (static_cast<float>(fontRows - row) - 0.5f) * spacing,
                            0.0f,
                        });
                    }
                }
                const float depthSeparation = std::max(2.0f * radius + 0.10f, spacing * 0.55f);
                for (std::size_t supportIndex = 0;
                     targets.size() < slot.droneIndices.size();
                     ++supportIndex) {
                    Vector3 support = supportCells[supportIndex % supportCells.size()];
                    const std::size_t depthLayer = 1 + supportIndex / supportCells.size();
                    support.z = -depthSeparation * static_cast<float>(depthLayer);
                    targets.push_back({support, false});
                }

                std::vector<bool> used(slot.droneIndices.size(), false);
                for (std::size_t targetIndex = 0; targetIndex < targets.size(); ++targetIndex) {
                    const Vector3 target = Vector3Transform(targets[targetIndex].position, transform);
                    int bestInSlot = -1;
                    float bestDistance = std::numeric_limits<float>::max();
                    for (int inSlot = 0; inSlot < static_cast<int>(slot.droneIndices.size()); ++inSlot) {
                        if (used[inSlot]) {
                            continue;
                        }
                        const Drone& candidate = drones[slot.droneIndices[inSlot]];
                        // Pool ownership is stable, but a glyph may change on
                        // the next ticker step. Pair with the closest current
                        // position so each drone only makes a local move.
                        const float distance = Vector3Distance(candidate.GetPosition(), target);
                        if (distance < bestDistance) {
                            bestDistance = distance;
                            bestInSlot = inSlot;
                        }
                    }
                    if (bestInSlot < 0) {
                        continue;
                    }

                    const int droneIndex = slot.droneIndices[bestInSlot];
                    used[bestInSlot] = true;
                    ownedBySlot[droneIndex] = true;
                    Drone& drone = drones[droneIndex];
                    drone.SetCharacterSlotId(slot.id);
                    drone.SetDisplayCell(true);
                    drone.SetDisplayVisible(targets[targetIndex].isLedPixel);
                    drone.SetCharID(characterId);
                    drone.SetDisplayColor(color);
                    if (isSwarmActive) {
                        const Vector3 staging = Vector3Transform(
                            GetSlotStagingLocalPosition(targets[targetIndex].position, static_cast<int>(targetIndex)),
                            transform);
                        drone.SetFlightPath(target, staging);
                    } else {
                        drone.SetTargetPosition(drone.GetHomePosition());
                    }
                }
                formedGlyph = true;
                ++characterId;
            }
        }

        if (formedGlyph) {
            continue;
        }

        // A blank or unsupported cell deliberately has no LED pixels, but it
        // still keeps every owned drone in a compact station-local lattice.
        // This preserves the user's no-disappearing rule without letting
        // empty spaces form a global bunch behind the display.
        for (int inSlot = 0; inSlot < static_cast<int>(slot.droneIndices.size()); ++inSlot) {
            const int droneIndex = slot.droneIndices[inSlot];
            ownedBySlot[droneIndex] = true;
            Drone& drone = drones[droneIndex];
            drone.SetCharacterSlotId(slot.id);
            drone.SetDisplayCell(true);
            drone.SetDisplayVisible(false);
            drone.SetCharID(-1);
            drone.SetDisplayColor(droneColor);
            const Vector3 parking = Vector3Transform(GetSlotParkingLocalPosition(slot, frameCell, inSlot), transform);
            if (isSwarmActive) {
                drone.SetFlightPath(parking, parking);
            } else {
                drone.SetTargetPosition(drone.GetHomePosition());
            }
        }
    }

    // This should only be reachable if an invalid configuration produced no
    // stations. Do not retain an obsolete character target in that case.
    for (int index = 0; index < static_cast<int>(drones.size()); ++index) {
        if (ownedBySlot[index]) {
            continue;
        }
        Drone& drone = drones[index];
        drone.SetCharacterSlotId(-1);
        drone.SetDisplayCell(false);
        drone.SetDisplayVisible(false);
        drone.SetCharID(-1);
        drone.SetDisplayColor(droneColor);
        if (isSwarmActive) {
            drone.SetTargetPosition(drone.GetHomePosition());
        } else {
            drone.SetTargetPosition(drone.GetHomePosition());
        }
    }
#endif
}

float DroneSwarm::GetMinimumPlannedHeight() const {
    if (!isSwarmActive || drones.empty()) {
        return -1.0f;
    }
    float minimum = std::numeric_limits<float>::max();
    bool hasDisplayDrone = false;
    for (const Drone& drone : drones) {
        if (!drone.IsDisplayCell()) {
            continue;
        }
        minimum = std::min(minimum, drone.GetTargetPosition().y);
        hasDisplayDrone = true;
    }
    return hasDisplayDrone ? minimum : -1.0f;
}

float DroneSwarm::GetMaximumPlannedHeight() const {
    if (!isSwarmActive || drones.empty()) {
        return -1.0f;
    }
    float maximum = -std::numeric_limits<float>::max();
    bool hasDisplayDrone = false;
    for (const Drone& drone : drones) {
        if (!drone.IsDisplayCell()) {
            continue;
        }
        maximum = std::max(maximum, drone.GetMaximumPlannedHeight());
        hasDisplayDrone = true;
    }
    return hasDisplayDrone ? maximum : -1.0f;
}

bool DroneSwarm::SetTickerReelView(const message_ticker::TickerState& state) {
    const std::span<const message_ticker::ReelCell> nextCells(state.reel.cells);
    const bool nextDrivesDisplay = !nextCells.empty();
    const std::size_t nextOffset = nextCells.empty() ? 0 : state.offset % nextCells.size();
    const bool wasTickerDriven = tickerDrivesDisplay;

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

    if (nextDrivesDisplay) {
        // The ticker cache has a friendly "Waiting for messages" fallback,
        // but the physical formation should stay queued and dark until the
        // user actually types or submits text.
        if (state.builtFor.has_value()) {
            physicalTickerBuildConfig = state.builtFor->config;
        }
        const std::vector<std::vector<DisplayColumnTemplate>> rebuiltLanes =
            BuildMessageLaneStreams(physicalTickerBuildConfig);
        const std::optional<std::vector<std::size_t>> submittedContinuationCursors =
            submittedMessageHandoffId.has_value()
                ? FindContinuationCursorsAfterMessage(
                      physicalTickerBuildConfig, rebuiltLanes, submittedMessageHandoffId.value())
                : std::nullopt;
        // The marker applies to one rebuild only. Future ordinary reel
        // refreshes return to their normal configured start behavior.
        submittedMessageHandoffId.reset();
        const bool laneCountChanged = loopColumnStreamsByLine.size() != rebuiltLanes.size();
        if (queuePlaybackMode == QueuePlaybackMode::Looping && handoffColumnsRemaining != 0) {
            // A submitted/idle draft owns the incoming edge until its whole
            // snapshot has crossed the display.  Hold the freshly rebuilt
            // message reel until then so no off-screen draft prefix is lost.
            deferredLoopColumnStreamsByLine = rebuiltLanes;
            deferredLoopColumnStream = rebuiltLanes.empty()
                                           ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                                           : rebuiltLanes.front();
            deferredLoopNextColumnsByLine = submittedContinuationCursors.value_or(
                std::vector<std::size_t>(rebuiltLanes.size(), 0));
        } else {
            loopColumnStreamsByLine = rebuiltLanes;
            loopColumnStream = rebuiltLanes.empty()
                                   ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                                   : rebuiltLanes.front();
            if (submittedContinuationCursors.has_value()) {
                nextLoopColumnsByLine = submittedContinuationCursors.value();
                nextLoopColumn = nextLoopColumnsByLine.empty() ? 0 : nextLoopColumnsByLine.front();
            }
        }
        if ((!wasTickerDriven || !queueDisplayInitialized || laneCountChanged) &&
            queuePlaybackMode != QueuePlaybackMode::Typing) {
            queuePlaybackMode = QueuePlaybackMode::Looping;
            if (laneCountChanged && queueDisplayInitialized) {
                ReleaseActiveDisplayColumnsToQueue();
            }
            nextLoopColumnsByLine.assign(loopColumnStreamsByLine.size(), 0);
            nextLoopColumn = 0;
            SeedQueueDisplayLanes(
                loopColumnStreamsByLine,
                true,
                nextLoopColumnsByLine,
                !laneCountChanged);
        } else if (queuePlaybackMode == QueuePlaybackMode::Looping && handoffColumnsRemaining == 0) {
            // Keep the currently seated formation intact; the refreshed reel
            // becomes the source for columns entering from the right.
            if (!submittedContinuationCursors.has_value()) {
                nextLoopColumnsByLine.assign(loopColumnStreamsByLine.size(), 0);
                nextLoopColumn = 0;
            }
            // Glyph IDs are local to a physical-column stream. A reservation
            // that was made at the old stream's right edge must not be
            // applied to a new stream that happens to reuse the same ID.
            pendingGlyphAdmissions.clear();
        }
    }
    AssignDroneTargets();
    return true;
}

void DroneSwarm::BeginDisplayLoop() {
    if (queuePlaybackMode == QueuePlaybackMode::Looping) {
        return;
    }

    const int lineCount = std::max(1, displayMaxLines);
    const int typingLine = lineCount - 1;
    const std::size_t remainingTypingColumns =
        nextTypingColumn < typingColumnStream.size()
            ? typingColumnStream.size() - nextTypingColumn
            : 0;

    // A handoff is not a second trip through the whole typed message.  The
    // already-visible columns keep moving left in their current formation;
    // only the physical columns that have not reached the right edge yet get
    // to finish entering.  This prevents the old full-viewport blank pause
    // and preserves every queue lane in place.
    if (remainingTypingColumns != 0) {
        deferredLoopColumnStreamsByLine = loopColumnStreamsByLine;
        if (deferredLoopColumnStreamsByLine.empty()) {
            deferredLoopColumnStreamsByLine.assign(
                static_cast<std::size_t>(lineCount),
                std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
        }
        loopColumnStreamsByLine.assign(
            static_cast<std::size_t>(lineCount),
            std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
        loopColumnStreamsByLine[static_cast<std::size_t>(typingLine)].assign(
            typingColumnStream.begin() + static_cast<std::ptrdiff_t>(nextTypingColumn),
            typingColumnStream.end());
        loopColumnStream = loopColumnStreamsByLine[static_cast<std::size_t>(typingLine)];
        nextLoopColumnsByLine.assign(static_cast<std::size_t>(lineCount), 0);
        nextLoopColumn = nextLoopColumnsByLine.front();
    } else {
        // Nothing remains behind the active edge, so the normal loop can
        // feed the right side on the very next movement.  Do not reseed or
        // release the current formation: its drones retain their lane and
        // FIFO order while they leave naturally.
        deferredLoopColumnStream.clear();
        deferredLoopColumnStreamsByLine.clear();
    }
    if (loopColumnStreamsByLine.empty()) {
        loopColumnStreamsByLine.assign(
            static_cast<std::size_t>(lineCount),
            std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
        loopColumnStreamsByLine.front() = loopColumnStream.empty()
                                              ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                                              : loopColumnStream;
    }
    if (nextLoopColumnsByLine.size() != loopColumnStreamsByLine.size()) {
        nextLoopColumnsByLine.assign(loopColumnStreamsByLine.size(), 0);
    }

    queuePlaybackMode = QueuePlaybackMode::Looping;
    handoffColumnsRemaining = remainingTypingColumns;
    liveDraftAuthorId.reset();
    if (!queueDisplayInitialized) {
        SeedQueueDisplayLanes(loopColumnStreamsByLine, true, nextLoopColumnsByLine);
    }
    if (tickerDrivesDisplay) {
        AssignDroneTargets();
    }
}

void DroneSwarm::BeginDisplayLoopForSubmission() {
    // Mark only a live typing handoff. A caller may invoke this before an
    // invalid/empty submission, in which case AppendMessage never consumes
    // the marker and it is harmlessly cleared on the next live draft.
    awaitingSubmittedMessageHandoff = queuePlaybackMode == QueuePlaybackMode::Typing;
    submittedMessageHandoffId.reset();
    BeginDisplayLoop();
}

bool DroneSwarm::AdvanceDisplayLoop(const std::size_t columns) {
    if (queuePlaybackMode != QueuePlaybackMode::Looping || columns == 0) {
        return false;
    }
    if (loopColumnStreamsByLine.empty()) {
        loopColumnStreamsByLine.assign(
            static_cast<std::size_t>(std::max(1, displayMaxLines)),
            std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()});
        loopColumnStreamsByLine.front() = loopColumnStream.empty()
                                              ? std::vector<DisplayColumnTemplate>{MakeBlankDisplayColumn()}
                                              : loopColumnStream;
        nextLoopColumnsByLine.assign(loopColumnStreamsByLine.size(), nextLoopColumn);
    }
    if (!queueDisplayInitialized) {
        SeedQueueDisplayLanes(loopColumnStreamsByLine, true, nextLoopColumnsByLine);
    }

    const int columnsPerLine = std::max(1, tickerColumnCount);
    const int lineCount = std::max(1, displayMaxLines);
    const std::size_t visibleCount = static_cast<std::size_t>(columnsPerLine) * lineCount;
    if (activeDisplayColumns.size() != visibleCount) {
        SeedQueueDisplayLanes(loopColumnStreamsByLine, true, nextLoopColumnsByLine);
    }

    AdvanceDisplayLanes(loopColumnStreamsByLine, nextLoopColumnsByLine, columns, true);

    RefreshTickerFrame();
    return true;
}

bool DroneSwarm::AdvanceTypingDisplay(const std::size_t columns) {
    if (queuePlaybackMode != QueuePlaybackMode::Typing || columns == 0) {
        return false;
    }
    if (!queueDisplayInitialized) {
        const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
        SeedQueueDisplay(blanks, true, 0);
    }

    bool moved = false;
    if (nextTypingColumn < typingTextColumnCount && !typingColumnStream.empty()) {
        // A live draft is finite: unlike the message loop, do not wrap back
        // to its first character while the user is still typing.
        const std::size_t pendingColumns = typingTextColumnCount - nextTypingColumn;
        const std::size_t count = std::min(columns, pendingColumns);
        moved = AdvanceDisplayColumns(
            typingColumnStream, nextTypingColumn, count, false, false);
    } else {
        // Keep the current word travelling at the same rate while the user
        // pauses between keys. Blank columns enter from the right until a new
        // typed physical column is available at the next scheduled interval.
        const std::vector<DisplayColumnTemplate> blanks{MakeBlankDisplayColumn()};
        std::size_t blankCursor = 0;
        moved = AdvanceDisplayColumns(blanks, blankCursor, columns, false, true);
    }
    if (!moved) {
        return false;
    }

    RefreshTickerFrame();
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
    columnCount = std::max(1, columnCount);
    lineCount = std::max(1, lineCount);
    if (tickerColumnCount == columnCount && displayMaxLines == lineCount) {
        return;
    }
    tickerColumnCount = columnCount;
    displayMaxWidth = columnCount;
    displayMaxLines = lineCount;
    RebuildCharacterSlots();
    AssignDroneTargets();
}

void DroneSwarm::SetTickerScrollState(
    const float normalizedPhase,
    const float columnsPerSecond,
    const bool forceTargetRefresh) {
    const float nextPhase = std::clamp(normalizedPhase, 0.0f, 0.999999f);
    const float nextSpeed = std::max(0.0f, columnsPerSecond);
    if (!forceTargetRefresh &&
        std::fabs(displayScrollPhase - nextPhase) < 1.0e-6f &&
        std::fabs(displayScrollColumnsPerSecond - nextSpeed) < 1.0e-6f) {
        return;
    }

    displayScrollPhase = nextPhase;
    displayScrollColumnsPerSecond = nextSpeed;
    // This is deliberately per-frame while scrolling. The logical queue
    // still advances only at whole columns; the target position between those
    // decisions is a time-derived fraction and therefore has no visible hop.
    if (tickerDrivesDisplay && queueDisplayInitialized) {
        AssignDroneTargets();
    }
}

void DroneSwarm::SetWordGapColumns(const int columns) {
    const int nextGap = std::clamp(columns, 1, 16);
    if (wordGapColumns == nextGap) {
        return;
    }
    wordGapColumns = nextGap;

    // This setting is deliberately prospective.  The columns already seated,
    // flying, queued, or staged for the current draft keep their source
    // geometry and FIFO order.  Subsequent source construction (a newly
    // typed space or a refreshed incoming message lane) reads the new value.
    // Releasing and reseeding here used to make the live formation jump.
}

void DroneSwarm::SetDisplayMaxWidth(const int width) {
    // In the queue design this is already a physical CSV-column count.
    SetTickerGeometry(std::max(1, width), displayMaxLines);
}

void DroneSwarm::SetDisplayMaxLines(int lines) {
    SetTickerGeometry(tickerColumnCount, lines);
}

void DroneSwarm::SetTickerShowUserNames(const bool show) {
    if (showUserNamesInDisplay == show) {
        return;
    }
    showUserNamesInDisplay = show;
    if (tickerDrivesDisplay) {
        AssignDroneTargets();
    }
}

void DroneSwarm::SetDisplayGridVisible(const bool visible) { displayToggle = !visible; }
bool DroneSwarm::IsDisplayGridVisible() const { return !displayToggle; }
