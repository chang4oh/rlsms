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
    std::size_t gapCharacters = 8;
    ReelGeometry geometry{};

    friend bool operator==(const TickerBuildConfig&, const TickerBuildConfig&) = default;
};

struct TickerBuildKey {
    std::uint64_t messageRevision = 0;
    std::uint64_t userPresentationRevision = 0;
    TickerBuildConfig config{};

    friend bool operator==(const TickerBuildKey&, const TickerBuildKey&) = default;
};

struct TickerMotion {
    std::size_t charactersPerTick = 2;
    double tickIntervalSeconds = 0.120;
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

struct TypingSlot {
    UserId userId = 0;
    double lastEventSeconds = 0.0;
};

// Keep exactly one instance of this plain struct in long-lived app state.
// Never recreate it in a Dear ImGui draw call.
struct TickerState {
    TickerReel reel;
    std::optional<TickerBuildKey> builtFor;
    std::size_t offset = 0;
    double tickAccumulatorSeconds = 0.0;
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
// Each selected message becomes "AUTHOR: text" plus blank gap cells.
//
// HARD INVARIANT: `cells.size()` is strictly greater than the visible cell
// count. Padding is blank only - message cells are never repeated. Therefore
// one visible modulo window cannot contain the same message content twice.
TickerReel BuildTickerReel(
    std::span<const MessageRef> selectedMessages,
    std::span<const UserProfile> users,
    const ReelGeometry& geometry,
    std::size_t gapCharacters,
    std::string_view emptyStateText = "Waiting for messages...");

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

} // namespace message_ticker
