#pragma once
#include <algorithm>
#include <deque>
#include <vector>
#include <string>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <span>
#include <unordered_map>
#include "raylib.h"
#include "Drone.h"
#include "DroneDisplayLayout.h"
#include "MessageTicker.h"

struct FontPixel {
    char character;
    int rowIndex;
    int colIndex;
    bool droneOn;
};

// One pair of drones found closer together than the safety threshold during
// a ValidateSwarm() pass.
struct ProximityViolation {
    int droneA;
    int droneB;
    float distance;
};

class DroneSwarm {
private:
    std::vector<Drone> drones;
    int gridGroundSize;   // width and length of grid
    float gridSpacing;


    int totalDrones;
    int totalDroneRow;
    int totalDroneColumn;
    int activeDroneLimit;
    int activeDroneCount;

    float lightSpread;

    Color droneColor;
    Color droneDisplayColor;

    // Display & Grid Config
    float spacing;
    float radius;
    int gridLines;
    float gridWidth;
    float gridHeight;

    Vector3 displayOffset;
    Vector3 displayRotation;

    // Safety / Validation (Skybrush-style real-time proximity check)
    float proximitySafetyFactor;   // safety distance = spacing * proximitySafetyFactor
    float minPairwiseDistance;     // closest pair found on the last ValidateSwarm() pass, -1 if unchecked
    std::vector<ProximityViolation> proximityViolations;

    // Font & Text
    std::vector<FontPixel> fontData;
    std::unordered_map<char, std::vector<FontPixel>> charPixelMap;
    std::unordered_map<char, int> charWidthMap;
    std::string displayText;

    struct DisplayGlyph {
        char character = ' ';
        Color color = WHITE;
    };
    using DisplayLine = std::vector<DisplayGlyph>;

    // Retained only for compatibility with the legacy history renderer.  The
    // active display no longer creates or assigns these character pools.
    struct CharacterSlot {
        int id = -1;
        int line = 0;
        int column = 0;
        std::vector<int> droneIndices;
    };

    // The physical display is planned in the CSV's native unit: one
    // seven-high column.  A template contains only the lit rows for one
    // column; it owns no drone.  Ownership is deliberately transient: a
    // drone is pulled from the shared queue when a column enters at the
    // right edge and returns to that queue after it leaves the left edge.
    struct DisplayColumnTemplate {
        char character = ' ';
        Color color{255, 255, 255, 255};
        bool hasMessageColor = false;
        std::vector<int> litRows;
        // All physical CSV columns from one source glyph share this ID.  It
        // lets the queue reserve enough capacity for a complete glyph so an
        // exhausted fleet never lights only the middle of a letter.
        std::size_t glyphId = 0;
        std::size_t glyphColumnIndex = 0;
        std::size_t glyphColumnCount = 1;
    };

    struct ActiveDisplayColumn {
        DisplayColumnTemplate source;
        // Indexed by CSV row.  A value of -1 means that row is dark.
        std::vector<int> dronesByRow;
        // A source glyph ID is only unique inside one source stream.  Give
        // every admitted on-screen occurrence its own identity so rendering
        // can wait for all of its physical columns, even while messages or
        // lanes change underneath the display.
        std::uint64_t glyphInstanceId = 0;
        // New arrivals use the shallow behind-the-display staging point;
        // columns already on the board move directly left on later ticks.
        bool enteredFromQueue = false;
        // Assigned once, at the first active frame, so repeated scroll-target
        // updates adjust only the final leg instead of restarting the safe
        // transit/staging path.
        bool ingressPathAssigned = false;
    };

    // Each display line has seven physical row FIFOs behind it. The first
    // drone in a row is nearest the display's right edge; when it leaves for
    // a pixel, the rest of that *same row* move one place forward. Returning
    // drones join the back of their own row.
    struct QueueDrone {
        int droneIndex = -1;
    };

    struct QueueLane {
        // One FIFO for each of the CSV's physical rows.  Taking a pixel for
        // row 4 therefore takes a waiting drone already aligned to row 4,
        // rather than sending an arbitrary drone diagonally through the lane.
        std::vector<std::deque<QueueDrone>> dronesByRow;
    };

    enum class QueuePlaybackMode {
        Typing,
        Looping,
    };

    struct PendingGlyphAdmission {
        std::size_t glyphId = 0;
        std::size_t remainingDrones = 0;
        std::size_t remainingColumns = 0;
        std::uint64_t glyphInstanceId = 0;
        bool admitted = false;
    };

    // This is a non-owning view of Runner's cached ticker reel. It is not a
    // second message/reel store: the view is rebound whenever the ticker cache
    // is rebuilt and AssignDroneTargets only runs when its revision or offset
    // changes.
    std::span<const message_ticker::ReelCell> tickerCells;
    std::size_t tickerOffset = 0;
    std::uint64_t tickerReelRevision = 0;
    bool tickerDrivesDisplay = false;
    message_ticker::TickerBuildConfig physicalTickerBuildConfig{};

    // One source of truth for sent messages. The ticker, 3D history view and
    // ImGui log all derive from this vector; none keeps a second message list.
    std::vector<message_ticker::UserProfile> users;
    std::vector<message_ticker::ChatMessage> messages;
    std::uint64_t messageRevision = 0;
    std::uint64_t userPresentationRevision = 0;
    message_ticker::MessageId nextMessageId = 1;
    message_ticker::UserId nextUserId = 1;
    std::uint64_t nextMessageSequence = 1;

    // The live draft is temporary presentation state, never a second message
    // list.  It can use the whole physical display while the user types.
    std::optional<message_ticker::UserId> liveDraftAuthorId;
    bool showUserNamesInDisplay = false;

    // Width is measured directly in native seven-high CSV columns per line.
    int tickerColumnCount = 1;

    // CSV metrics used to build exact physical columns.  `glyphSlotColumns`
    // remains available to the legacy grid diagnostics; `fontRows` comes
    // from the CSV rather than being assumed by the layout code.
    int glyphSlotColumns = 1;
    int fontRows = 7;
    int maxGlyphDrones = 1;
    // A literal space in a message becomes this many blank physical CSV
    // columns. It is an operator setting rather than a fixed font detail so
    // word separation can be adjusted without changing the source CSV.
    int wordGapColumns = 2;

    // Capacity is intentionally planned from the CSV average, not the most
    // expensive complete character.  Exact per-column demand is still used
    // when assigning a frame, so a dense column is never drawn partially.
    static constexpr int kAverageDronesPerDisplayColumn =
        static_cast<int>(drone_display::kAverageDronesPerDisplayColumn);
    static constexpr int kQueueColumnHeight =
        static_cast<int>(drone_display::kDronesPerQueueColumn);

    // This replaces the former permanent character-pool system.  Each visual
    // line owns a proportional, seven-row waiting lane and source stream.
    // A drone can only be borrowed by its own line, so separate messages do
    // not trade drones or flow into one another.
    std::vector<DisplayColumnTemplate> loopColumnStream;
    std::vector<std::vector<DisplayColumnTemplate>> loopColumnStreamsByLine;
    std::vector<DisplayColumnTemplate> typingColumnStream;
    // Absolute source-column ends for the editable characters in the live
    // draft.  Columns before `nextTypingColumn` are already on their way
    // through the display and deliberately stay immutable when the operator
    // edits the input.
    std::vector<std::size_t> typingDraftCharacterEnds;
    std::size_t typingTextColumnCount = 0;
    // A submitted draft gets a complete pass through the queue before a
    // freshly rebuilt message reel is allowed to replace its right-edge
    // source.  This preserves text longer than the visible display.
    std::vector<DisplayColumnTemplate> deferredLoopColumnStream;
    std::vector<std::vector<DisplayColumnTemplate>> deferredLoopColumnStreamsByLine;
    // Cursors travel with a deferred source.  This is especially important
    // after Enter: the submitted draft is already on screen, so the rebuilt
    // history must resume at the gap immediately following that message.
    std::vector<std::size_t> deferredLoopNextColumnsByLine;
    std::vector<ActiveDisplayColumn> activeDisplayColumns;
    std::vector<QueueLane> queueLanes;
    std::size_t nextLoopColumn = 0;
    std::vector<std::size_t> nextLoopColumnsByLine;
    // Zero means "not part of an admitted display glyph".  The remaining
    // values are monotonically allocated so two source streams can never
    // make their same local glyph IDs look like one physical character.
    std::uint64_t nextDisplayGlyphInstanceId = 1;
    // Logical columns are admitted at a cadence, but their positions move by
    // this fractional native-column offset every render frame.  Separating
    // source advancement from visual movement eliminates stop/go scrolling.
    float displayScrollPhase = 0.0f;
    float displayScrollColumnsPerSecond = 0.0f;
    // While a user is still typing, this is the next physical source column
    // that will enter at the display's right edge.
    std::size_t nextTypingColumn = 0;
    std::size_t handoffColumnsRemaining = 0;
    // `BeginDisplayLoopForSubmission` marks exactly one immediately appended
    // message.  Once the reel rebuilds, its cursor is placed after that
    // message rather than replaying its first column at the right edge.
    bool awaitingSubmittedMessageHandoff = false;
    std::optional<message_ticker::MessageId> submittedMessageHandoffId;
    std::vector<PendingGlyphAdmission> pendingGlyphAdmissions;
    QueuePlaybackMode queuePlaybackMode = QueuePlaybackMode::Looping;
    bool queueDisplayInitialized = false;

    std::vector<CharacterSlot> characterSlots;
    message_ticker::TickerDisplayFrame tickerFrame;

    // Rendering Data
    Mesh droneMesh;
    Texture2D droneTexture;
    Material droneMaterial;

    int displayMaxLines = 1;
    int displayMaxWidth = 1;
    int scrollIndex = 0;

    std::vector<std::string> ParseCSVLine(const std::string& line);
    std::vector<std::string> GetWrappedDisplayLines();
    std::vector<DisplayLine> GetHistoryDisplayLines();
    int GetGlyphAdvance(char character) const;
    void RebuildCharacterSlots();
    void RefreshTickerFrame();
    DisplayColumnTemplate MakeBlankDisplayColumn() const;
    std::vector<DisplayColumnTemplate> BuildPhysicalColumns(
        std::span<const message_ticker::ReelCell> cells) const;
    std::vector<DisplayColumnTemplate> BuildPhysicalColumns(
        std::string_view text,
        Color color,
        bool hasMessageColor) const;
    std::vector<std::vector<DisplayColumnTemplate>> BuildMessageLaneStreams(
        const message_ticker::TickerBuildConfig& config) const;
    std::optional<std::vector<std::size_t>> FindContinuationCursorsAfterMessage(
        const message_ticker::TickerBuildConfig& config,
        const std::vector<std::vector<DisplayColumnTemplate>>& streams,
        message_ticker::MessageId messageId) const;
    void InitializeQueueLanes(
        const std::vector<std::vector<DisplayColumnTemplate>>* sources = nullptr);
    std::size_t GetLaneQueueDroneCount(int line) const;
    std::size_t GetTotalQueuedDroneCount() const;
    bool CanReserveGlyphInLane(
        const std::vector<DisplayColumnTemplate>& source,
        std::size_t sourceIndex,
        int line) const;
    ActiveDisplayColumn TakeQueueColumn(const DisplayColumnTemplate& source, int line);
    ActiveDisplayColumn TakeIncomingDisplayColumn(
        const std::vector<DisplayColumnTemplate>& source,
        std::size_t sourceIndex,
        int line);
    std::size_t GetReservedGlyphDroneCount() const;
    void ReleaseActiveDisplayColumnsToQueue();
    void SeedQueueDisplay(
        const std::vector<DisplayColumnTemplate>& source,
        bool repeatSource,
        std::size_t firstSourceColumn = 0,
        bool preserveQueueOrder = false);
    bool AdvanceDisplayColumns(
        const std::vector<DisplayColumnTemplate>& source,
        std::size_t& sourceCursor,
        std::size_t columns,
        bool consumeDraftHandoff,
        bool repeatSource = true);
    void SeedQueueDisplayLanes(
        const std::vector<std::vector<DisplayColumnTemplate>>& sources,
        bool repeatSource,
        const std::vector<std::size_t>& firstSourceColumns = {},
        bool preserveQueueOrder = false);
    bool AdvanceDisplayLanes(
        const std::vector<std::vector<DisplayColumnTemplate>>& sources,
        std::vector<std::size_t>& sourceCursors,
        std::size_t columns,
        bool consumeDraftHandoff,
        bool repeatSource = true);
    bool AdvanceDisplayLane(
        const std::vector<DisplayColumnTemplate>& source,
        std::size_t& sourceCursor,
        int line,
        std::size_t columns,
        bool consumeDraftHandoff,
        bool repeatSource = true);
    void AssignQueueDisplayTargets(const Matrix& transform);
    Vector3 GetQueueLocalPosition(int line, int row, std::size_t queueIndex) const;
    Vector3 GetDisplayColumnLocalPosition(int line, int column, int row) const;
    Vector3 GetDisplayColumnStagingLocalPosition(int line, int column, int row) const;
    void AssignTickerDroneTargets(const Matrix& transform);
    void AssignHistoryDroneTargets(const Matrix& transform);
    Vector3 GetSlotParkingLocalPosition(
        const CharacterSlot& slot,
        const message_ticker::TickerFrameCell* frameCell,
        int droneInSlot) const;
    Vector3 GetSlotStagingLocalPosition(const Vector3& targetLocal, int droneInSlot) const;
    const message_ticker::TickerFrameCell* FindTickerFrameCell(const CharacterSlot& slot) const;

public:
    DroneSwarm(int gridGroundSize, float gridSpacing);
    ~DroneSwarm();

    void InitializeGraphics(Shader shader, float droneSpacing, float droneRadius, int slices);
    void LoadFontData(const std::string& filepath);

    bool IsSwarmActive();   // to check beginning of the program before write

    void CreateDrones(int totalCol, int totalRow);
    void SetDroneCount(int count);
    void AssignDroneTargets();
    void AnimateDrones();
    void ValidateSwarm(); // Skybrush-style real-time proximity check, run every frame from AnimateDrones()
    void DrawDrones();
    void DrawDisplayGrid();
    bool HandlePicking(Ray ray); // Returns true if a drone was picked

    // Input Handling / Mutations
    void ScrollUp();
    void ScrollDown();
    void AdjustDisplayWidth(int amount);
    void AdjustDisplayLines(int amount);
    void SetTickerGeometry(int physicalColumnsPerLine, int lineCount);
    void SetWordGapColumns(int columns);
    void SetDisplayMaxWidth(int width);
    void SetDisplayMaxLines(int lines);
    void SetDisplayGridVisible(bool visible);
    bool IsDisplayGridVisible() const;

    void ToggleSwarmActive();
    void ResetGround();
    void ResetDisplay();
    void RandomizeColor();

    void AddDisplayOffset(Vector3 delta);
    void AddDisplayRotation(Vector3 delta);
    void AdjustGridWidth(int delta);
    void AdjustGridLines(int delta);
    void AdjustDroneCount(int rowDelta);
    void AdjustLightSpread(float delta);

    void ProcessTyping(int key);
    void ProcessBackspace();
    void ProcessEnter();

    // Message mutations live here so every derived view observes the same
    // change. `SetLiveDraft` is intentionally separate: it is unsent UI
    // state, not a second message store.
    void UpsertUser(message_ticker::UserProfile user);
    message_ticker::UserId AddUser(std::string displayName, message_ticker::Rgba8 color);
    bool RemoveUser(message_ticker::UserId id);
    message_ticker::MessageId AppendMessage(
        message_ticker::UserId authorId,
        std::string text,
        std::int64_t sentAtUnixMilliseconds);
    bool UpdateMessageText(message_ticker::MessageId id, std::string text);
    bool DeleteMessage(message_ticker::MessageId id);
    void SetLiveDraft(std::string text);
    void SetLiveDraft(message_ticker::UserId authorId, std::string text);

    // Feeds the exact cached circular reel to the physical drone display.
    // The CSV glyph map and current display transform remain responsible for
    // character width, positioning and drone assignment.
    bool SetTickerReelView(const message_ticker::TickerState& state);
    // Preserve the currently visible typing frame, then circulate it left
    // through the display.  Enter and an idle timeout both use this handoff.
    void BeginDisplayLoop();
    // Same handoff, but marks the message that is appended immediately after
    // this call so that it does not replay at the right edge.
    void BeginDisplayLoopForSubmission();
    // Move physical CSV columns from right to left.  Returns false while a
    // live draft owns the display or there is no initialized queue formation.
    bool AdvanceDisplayLoop(std::size_t columns = 1);
    // While typing, feed the next not-yet-shown CSV columns in from the right
    // edge. Existing text keeps moving left along the same display path.
    bool AdvanceTypingDisplay(std::size_t columns = 1);
    // Sets the visual fraction between logical physical-column admissions and
    // the corresponding constant scroll speed. Called once per render frame.
    void SetTickerScrollState(
        float normalizedPhase,
        float columnsPerSecond,
        bool forceTargetRefresh = false);
    bool IsDisplayLooping() const { return queuePlaybackMode == QueuePlaybackMode::Looping; }
    bool IsTypingDisplayActive() const { return queuePlaybackMode == QueuePlaybackMode::Typing; }
    bool HasPendingTypingColumns() const {
        return queuePlaybackMode == QueuePlaybackMode::Typing &&
               nextTypingColumn < typingTextColumnCount;
    }
    std::size_t GetTickerViewportCharacterCapacity() const;
    const message_ticker::TickerDisplayFrame& GetTickerDisplayFrame() const { return tickerFrame; }
    void SetTickerShowUserNames(bool show);
    bool IsTickerShowingUserNames() const { return showUserNamesInDisplay; }

    // The physical grid is a diagnostic overlay, so keep it hidden until the
    // operator explicitly turns it on with F6 or the display panel.
    bool displayToggle = true;
    bool isSwarmActive;

    // Getters for HUD
    int GetTotalDrones() const { return totalDrones; }
    int GetGridRows() const { return totalDroneRow; }
    int GetGridCols() const { return totalDroneColumn; }
    std::string GetDisplayText() const { return displayText; }
    const std::vector<message_ticker::UserProfile>& GetUsers() const { return users; }
    const std::vector<message_ticker::ChatMessage>& GetMessages() const { return messages; }
    std::uint64_t GetMessageRevision() const { return messageRevision; }
    std::uint64_t GetUserPresentationRevision() const { return userPresentationRevision; }
    Matrix GetDisplayTransform() const;

    Vector3 GetDisplayOffset() const { return displayOffset; }
    Vector3 GetDisplayRotation() const { return displayRotation; }
    int GetDisplayMaxLines() const { return displayMaxLines; }
    // Physical seven-high columns per line.  This is calculated from the
    // available drone count at ~3 drones per column and the selected lines.
    int GetTickerColumns() const { return tickerColumnCount; }
    // Physical CSV columns used by the F6 grid.
    int GetDisplayMaxWidth() const { return displayMaxWidth; }
    // Compatibility name for older HUD code; a ready unit is now one
    // physical CSV column, not a permanently owned character station.
    int GetReadyCharacterSlotCount() const { return static_cast<int>(activeDisplayColumns.size()); }
    // Retained diagnostics for the older history renderer; the active queue
    // instead reports GetActiveDisplayDroneCount and GetQueuedDroneCount.
    int GetAssignedDisplayDroneCount() const { return totalDrones; }
    int GetCharacterPoolDroneCount() const;
    int GetSupportDroneCount() const { return std::max(0, totalDrones - GetCharacterPoolDroneCount()); }
    int GetGlyphStationColumns() const { return glyphSlotColumns; }
    int GetFontRows() const { return fontRows; }
    // Legacy diagnostic: the densest glyph's total lit pixels.
    int GetDronesPerCharacterSlot() const { return maxGlyphDrones; }
    int GetSmallestCharacterPoolSize() const;
    int GetLargestCharacterPoolSize() const;
    int GetSlotsPerLine() const;
    int GetRequiredDronesForFullGrid() const;
    int GetOptimalDisplayWidthForLines(int lines) const;
    int GetAverageDronesPerColumn() const { return kAverageDronesPerDisplayColumn; }
    int GetWordGapColumns() const { return wordGapColumns; }
    int GetVisibleDisplayColumnCount() const {
        return std::max(1, tickerColumnCount) * std::max(1, displayMaxLines);
    }
    int GetQueuedDroneCount() const { return static_cast<int>(GetTotalQueuedDroneCount()); }
    int GetActiveDisplayDroneCount() const;
    int GetQueuedDroneCountForLine(int line) const {
        return static_cast<int>(GetLaneQueueDroneCount(line));
    }
    // Per-row queue diagnostics. Rows are indexed from 0 at the first CSV
    // row, so the weighted seven-row layout is observable without exposing
    // the queue's drone ownership.
    int GetQueuedDroneCountForLineRow(int line, int row) const;
    int GetActiveDisplayDroneCountForLine(int line) const;
    int GetQueueColumnCount() const;
    float GetMaximumDroneSpeed() const { return Drone::GetMaximumSpeed(); }
    float GetDisplaySpacing() const { return spacing; }
    float GetMinimumPlannedHeight() const;
    float GetMaximumPlannedHeight() const;

    // Getters for the proximity safety check
    bool HasProximityViolations() const { return !proximityViolations.empty(); }
    int GetProximityViolationCount() const { return (int)proximityViolations.size(); }
    float GetMinPairwiseDistance() const { return minPairwiseDistance; }
};
