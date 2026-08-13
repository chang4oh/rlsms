#pragma once

// Core ticker logic deliberately has no Raylib or Dear ImGui dependency.
// Selection, reel construction, caching, scrolling, and typing debounce are
// all deterministic and unit-testable here; MessageTickerImGui.cpp only draws
// the already-cached reel.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace message_ticker {

using MessageId = std::uint64_t;
using UserId = std::uint64_t;

struct Rgba8 {
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
    std::uint8_t a = 255;

    friend constexpr bool operator==(const Rgba8&, const Rgba8&) = default;
};

struct UserProfile {
    UserId id = 0;
    std::string displayName;
    Rgba8 color{};
    bool active = true;

    friend bool operator==(const UserProfile&, const UserProfile&) = default;
};

// `sequence` is assigned by the source-of-truth message store. It makes the
// chronological result deterministic when timestamps happen to be equal.
struct ChatMessage {
    MessageId id = 0;
    UserId authorId = 0;
    std::string text;
    std::int64_t sentAtUnixMilliseconds = 0;
    std::uint64_t sequence = 0;
};

enum class TickerMode {
    Global,
    PerUser,
    SpecificUsers,
};

struct TickerSelection {
    TickerMode mode = TickerMode::Global;
    std::size_t globalCount = 3;
    std::size_t perUserCount = 1;
    std::vector<UserId> specificUserIds;

    friend bool operator==(const TickerSelection&, const TickerSelection&) = default;
};

struct ReelGeometry {
    std::size_t charsPerLine = 30;
    std::size_t lineCount = 3;

    friend constexpr bool operator==(const ReelGeometry&, const ReelGeometry&) = default;
};

// Only these values make a reel stale. Scroll timing and typing visibility do
// not appear here, so neither can accidentally force a per-frame rebuild.
struct TickerBuildConfig {
    TickerSelection selection;
    // Keep the loop readable without leaving a long silent section between
    // messages. Operators can still increase this from the display panel.
    std::size_t gapCharacters = 2;
    ReelGeometry geometry{};
    // Presentation-only switch for the ticker and physical drone display.
    // The message store and the ordinary history UI always retain author
    // information; this merely avoids spending scarce character stations on
    // names unless the operator asks to show them.
    bool showAuthorNames = false;
    // A second renderer can have a different physical viewport from ImGui.
    // This extends the strict blank-padding invariant to its largest possible
    // window without changing the ImGui line layout.
    std::size_t minimumVisibleCellCount = 0;

    friend bool operator==(const TickerBuildConfig&, const TickerBuildConfig&) = default;
};

struct TickerBuildKey {
    std::uint64_t messageRevision = 0;
    std::uint64_t userPresentationRevision = 0;
    TickerBuildConfig config{};

    friend bool operator==(const TickerBuildKey&, const TickerBuildKey&) = default;
};

struct TickerMotion {
    // A physical drone formation advances native CSV columns at a fixed
    // cadence. The runner intentionally does not wait for departing drones to
    // settle in the queue before the next column enters.
    std::size_t charactersPerTick = 1;
    double tickIntervalSeconds = 0.250;
    bool paused = false;
};

struct ReelCell {
    char character = ' ';
    Rgba8 color{};
    bool hasMessageColor = false;
};

struct TickerReel {
    std::vector<ReelCell> cells;
};

// A renderer-facing, already-laid-out view of the cached reel. It contains no
// second message store: adapters may rebuild this short frame when the scroll
// offset, typing preview, or physical glyph geometry changes.
struct TickerFrameCell {
    ReelCell cell{};
    int line = 0;            // Top-to-bottom display line.
    int column = 0;          // Logical character-station column.
    // Physical CSV column. This is packed per line from the glyph's real
    // width, so adjacent characters have exactly one blank CSV column.
    int physicalColumn = 0;
    int advanceColumns = 1;  // Its CSV advance, including its trailing space.
    bool isTypingPreview = false;
};

struct TickerDisplayFrame {
    int columnCount = 1;
    int lineCount = 1;
    std::vector<TickerFrameCell> cells;
};

struct TypingSlot {
    UserId userId = 0;
    double lastEventSeconds = 0.0;
};

struct TypingPresence {
    UserId userId = 0;
    std::string draft;
    double lastEventSeconds = 0.0;
};

struct TypingPresenceState {
    std::vector<TypingPresence> entries;
    std::optional<UserId> displayedUserId;
    double displayedSinceSeconds = 0.0;
};

// Keep exactly one instance of this plain struct in long-lived app state.
// Never recreate it in a Dear ImGui draw call.
struct TickerState {
    TickerReel reel;
    std::optional<TickerBuildKey> builtFor;
    // Changes only when the cached reel is rebuilt. Renderers can use this to
    // notice a new vector even if its address and size happened to be reused.
    std::uint64_t reelRevision = 0;
    std::size_t offset = 0;
    double tickAccumulatorSeconds = 0.0;
    TypingPresenceState typingPresence;
    // Kept for compatibility with the original single-slot helpers. New UI
    // uses typingPresence so several recently active users can rotate.
    std::optional<TypingSlot> typing;
};

using MessageRef = std::reference_wrapper<const ChatMessage>;

// Pure selection. The input history is never mutated or retained. Its result
// is oldest-to-newest using (timestamp, sequence, ID) ordering.
std::vector<MessageRef> SelectMessagesForTicker(
    std::span<const ChatMessage> fullHistory,
    const TickerSelection& selection);

// Normalizes cache inputs: selected IDs are sorted/de-duplicated, a blank gap
// is always present, and a geometry has at least one cell in each direction.
TickerBuildConfig CanonicalizeBuildConfig(TickerBuildConfig config);

// Builds the flat sequence of colored characters once per cache invalidation.
// Each selected message becomes either "text" or "AUTHOR: text", followed
// by blank gap cells.
//
// HARD INVARIANT: `cells.size()` is strictly greater than the visible cell
// count. Padding is blank only - message cells are never repeated. Therefore
// one visible modulo window cannot contain the same message content twice.
TickerReel BuildTickerReel(
    std::span<const MessageRef> selectedMessages,
    std::span<const UserProfile> users,
    const ReelGeometry& geometry,
    std::size_t gapCharacters,
    std::string_view emptyStateText = "Waiting for messages...",
    std::size_t minimumVisibleCellCount = 0,
    bool showAuthorNames = true);

// Compare the plain build key and rebuild only when a real source/config/
// geometry change happened. Rebuilding retains the old offset modulo the new
// reel size.
bool EnsureTickerReel(
    TickerState& state,
    std::span<const ChatMessage> fullHistory,
    std::span<const UserProfile> users,
    std::uint64_t messageRevision,
    std::uint64_t userPresentationRevision,
    TickerBuildConfig config);

// Accumulates elapsed time and advances only after whole tick intervals. The
// cached reel is never shifted or rebuilt by this function.
void AdvanceTicker(TickerState& state, double deltaSeconds, const TickerMotion& motion);

// Circular, allocation-free cell lookup for a renderer.
const ReelCell& VisibleCellAt(const TickerState& state, std::size_t visibleIndex);

// One shared typing slot with debounce. Local input and future remote typing
// events both call NoteTyping; no per-user timer/list is needed.
void NoteTyping(TickerState& state, UserId userId, double nowSeconds);
std::optional<UserId> CurrentTypingUser(
    TickerState& state,
    double nowSeconds,
    double holdSeconds);
void ClearTypingFor(TickerState& state, UserId userId);

// Multi-user typing presence stays separate from the message/reel cache. The
// displayed user is held for a dwell period before rotating to another active
// typer, then disappears after a silence timeout.
void NoteTyping(
    TypingPresenceState& state,
    UserId userId,
    std::string draft,
    double nowSeconds);
std::optional<TypingPresence> CurrentTypingPresence(
    TypingPresenceState& state,
    double nowSeconds,
    double staleSeconds,
    double dwellSeconds);
void ClearTypingFor(TypingPresenceState& state, UserId userId);

} // namespace message_ticker
