#include "MessageTicker.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace message_ticker {
namespace {

bool IsBefore(const ChatMessage& left, const ChatMessage& right) {
    if (left.sentAtUnixMilliseconds != right.sentAtUnixMilliseconds) {
        return left.sentAtUnixMilliseconds < right.sentAtUnixMilliseconds;
    }
    if (left.sequence != right.sequence) {
        return left.sequence < right.sequence;
    }
    return left.id < right.id;
}

std::vector<const ChatMessage*> OrderedHistory(std::span<const ChatMessage> history) {
    std::vector<const ChatMessage*> ordered;
    ordered.reserve(history.size());
    for (const ChatMessage& message : history) {
        ordered.push_back(&message);
    }
    std::sort(ordered.begin(), ordered.end(), [](const ChatMessage* left, const ChatMessage* right) {
        return IsBefore(*left, *right);
    });
    return ordered;
}

std::vector<MessageRef> ToReferences(const std::vector<const ChatMessage*>& messages) {
    std::vector<MessageRef> result;
    result.reserve(messages.size());
    for (const ChatMessage* message : messages) {
        result.emplace_back(*message);
    }
    return result;
}

std::vector<MessageRef> TakeLast(std::vector<const ChatMessage*> messages, std::size_t count) {
    if (count == 0 || messages.empty()) {
        return {};
    }
    const std::size_t first = messages.size() > count ? messages.size() - count : 0;
    std::vector<const ChatMessage*> tail(
        messages.begin() + static_cast<std::ptrdiff_t>(first), messages.end());
    return ToReferences(tail);
}

std::size_t VisibleCharacterCount(const ReelGeometry& geometry) {
    const std::size_t charsPerLine = std::max<std::size_t>(1, geometry.charsPerLine);
    const std::size_t lineCount = std::max<std::size_t>(1, geometry.lineCount);
    if (charsPerLine > std::numeric_limits<std::size_t>::max() / lineCount) {
        throw std::overflow_error("Ticker geometry is too large");
    }
    return charsPerLine * lineCount;
}

const UserProfile* FindUser(std::span<const UserProfile> users, UserId id) {
    const auto it = std::find_if(users.begin(), users.end(), [id](const UserProfile& user) {
        return user.id == id;
    });
    return it == users.end() ? nullptr : &*it;
}

std::string UppercaseAscii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char character : text) {
        if (character >= 'a' && character <= 'z') {
            result.push_back(static_cast<char>(character - 'a' + 'A'));
        } else {
            result.push_back(character);
        }
    }
    return result;
}

void AppendText(std::vector<ReelCell>& cells, std::string_view text, const Rgba8& color, bool hasColor) {
    cells.reserve(cells.size() + text.size());
    for (const char character : text) {
        cells.push_back({character, color, hasColor});
    }
}

std::size_t MultiplyModulo(std::size_t left, std::size_t right, std::size_t modulus) {
    std::size_t result = 0;
    left %= modulus;
    while (right != 0) {
        if ((right & 1U) != 0U) {
            result = (result + left) % modulus;
        }
        left = (left + left) % modulus;
        right >>= 1U;
    }
    return result;
}

} // namespace

std::vector<MessageRef> SelectMessagesForTicker(
    const std::span<const ChatMessage> fullHistory,
    const TickerSelection& selection) {
    const std::vector<const ChatMessage*> ordered = OrderedHistory(fullHistory);

    switch (selection.mode) {
    case TickerMode::Global:
        return TakeLast(ordered, selection.globalCount);

    case TickerMode::SpecificUsers: {
        if (selection.globalCount == 0 || selection.specificUserIds.empty()) {
            return {};
        }
        const std::unordered_set<UserId> allowedUsers(
            selection.specificUserIds.begin(), selection.specificUserIds.end());
        std::vector<const ChatMessage*> filtered;
        filtered.reserve(ordered.size());
        for (const ChatMessage* message : ordered) {
            if (allowedUsers.contains(message->authorId)) {
                filtered.push_back(message);
            }
        }
        return TakeLast(std::move(filtered), selection.globalCount);
    }

    case TickerMode::PerUser: {
        if (selection.perUserCount == 0) {
            return {};
        }
        std::unordered_map<UserId, std::size_t> pickedPerUser;
        std::vector<const ChatMessage*> picked;
        picked.reserve(ordered.size());
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            const ChatMessage* message = *it;
            std::size_t& count = pickedPerUser[message->authorId];
            if (count < selection.perUserCount) {
                picked.push_back(message);
                ++count;
            }
        }
        std::sort(picked.begin(), picked.end(), [](const ChatMessage* left, const ChatMessage* right) {
            return IsBefore(*left, *right);
        });
        return ToReferences(picked);
    }
    }

    return {};
}

TickerBuildConfig CanonicalizeBuildConfig(TickerBuildConfig config) {
    config.gapCharacters = std::max<std::size_t>(1, config.gapCharacters);
    config.geometry.charsPerLine = std::max<std::size_t>(1, config.geometry.charsPerLine);
    config.geometry.lineCount = std::max<std::size_t>(1, config.geometry.lineCount);
    std::sort(config.selection.specificUserIds.begin(), config.selection.specificUserIds.end());
    config.selection.specificUserIds.erase(
        std::unique(config.selection.specificUserIds.begin(), config.selection.specificUserIds.end()),
        config.selection.specificUserIds.end());
    return config;
}

TickerReel BuildTickerReel(
    const std::span<const MessageRef> selectedMessages,
    const std::span<const UserProfile> users,
    const ReelGeometry& geometry,
    const std::size_t gapCharacters,
    const std::string_view emptyStateText,
    const std::size_t minimumVisibleCellCount,
    const bool showAuthorNames) {
    const ReelGeometry normalizedGeometry{
        std::max<std::size_t>(1, geometry.charsPerLine),
        std::max<std::size_t>(1, geometry.lineCount),
    };
    const std::size_t visibleCount = std::max(
        VisibleCharacterCount(normalizedGeometry),
        minimumVisibleCellCount);
    const std::size_t gap = std::max<std::size_t>(1, gapCharacters);

    TickerReel reel;
    for (const MessageRef selected : selectedMessages) {
        const ChatMessage& message = selected.get();
        const UserProfile* user = FindUser(users, message.authorId);
        const std::string author = UppercaseAscii(user != nullptr && !user->displayName.empty()
                                                      ? std::string_view(user->displayName)
                                                      : std::string_view("Unknown"));
        const Rgba8 color = user != nullptr ? user->color : Rgba8{};
        const bool hasColor = user != nullptr;

        if (showAuthorNames) {
            AppendText(reel.cells, author, color, hasColor);
            AppendText(reel.cells, ": ", color, hasColor);
        }
        AppendText(reel.cells, message.text, color, hasColor);
        reel.cells.insert(reel.cells.end(), gap, ReelCell{});
    }

    if (reel.cells.empty()) {
        AppendText(reel.cells, emptyStateText, Rgba8{}, false);
    }

    // Never repeat content to make a ring longer. This is the no-duplicate
    // invariant: every cell after real content is blank padding only.
    if (visibleCount == std::numeric_limits<std::size_t>::max()) {
        throw std::overflow_error("Ticker geometry has no representable padding cell");
    }
    const std::size_t minimumLength = visibleCount + 1;
    if (reel.cells.size() < minimumLength) {
        reel.cells.resize(minimumLength, ReelCell{});
    }
    assert(reel.cells.size() > visibleCount);
    return reel;
}

bool EnsureTickerReel(
    TickerState& state,
    const std::span<const ChatMessage> fullHistory,
    const std::span<const UserProfile> users,
    const std::uint64_t messageRevision,
    const std::uint64_t userPresentationRevision,
    TickerBuildConfig config) {
    config = CanonicalizeBuildConfig(std::move(config));
    const TickerBuildKey key{messageRevision, userPresentationRevision, config};
    if (state.builtFor.has_value() && state.builtFor.value() == key) {
        return false;
    }

    const std::vector<MessageRef> selected = SelectMessagesForTicker(fullHistory, config.selection);
    state.reel = BuildTickerReel(
        selected,
        users,
        config.geometry,
        config.gapCharacters,
        "Waiting for messages...",
        config.minimumVisibleCellCount,
        config.showAuthorNames);
    state.offset = state.reel.cells.empty() ? 0 : state.offset % state.reel.cells.size();
    ++state.reelRevision;
    state.builtFor = key;
    return true;
}

void AdvanceTicker(TickerState& state, const double deltaSeconds, const TickerMotion& motion) {
    if (state.reel.cells.empty()) {
        state.offset = 0;
        state.tickAccumulatorSeconds = 0.0;
        return;
    }
    if (motion.paused || motion.tickIntervalSeconds <= 0.0 || !std::isfinite(motion.tickIntervalSeconds)) {
        return;
    }
    if (deltaSeconds <= 0.0 || !std::isfinite(deltaSeconds)) {
        return;
    }

    state.tickAccumulatorSeconds += deltaSeconds;
    constexpr double kTickEpsilon = 1.0e-9;
    const double wholeTicksAsDouble = std::floor(
        (state.tickAccumulatorSeconds + kTickEpsilon) / motion.tickIntervalSeconds);
    if (wholeTicksAsDouble < 1.0) {
        return;
    }

    const auto wholeTicks = static_cast<std::uint64_t>(wholeTicksAsDouble);
    state.tickAccumulatorSeconds -= static_cast<double>(wholeTicks) * motion.tickIntervalSeconds;
    if (state.tickAccumulatorSeconds < 0.0) {
        state.tickAccumulatorSeconds = 0.0;
    }

    const std::size_t reelLength = state.reel.cells.size();
    const std::size_t ticksModulo = static_cast<std::size_t>(wholeTicks % reelLength);
    const std::size_t shift = MultiplyModulo(ticksModulo, motion.charactersPerTick % reelLength, reelLength);
    state.offset = (state.offset + shift) % reelLength;
}

const ReelCell& VisibleCellAt(const TickerState& state, const std::size_t visibleIndex) {
    assert(!state.reel.cells.empty());
    return state.reel.cells[(state.offset + visibleIndex) % state.reel.cells.size()];
}

void NoteTyping(TickerState& state, const UserId userId, const double nowSeconds) {
    state.typing = TypingSlot{userId, nowSeconds};
}

std::optional<UserId> CurrentTypingUser(
    TickerState& state,
    const double nowSeconds,
    const double holdSeconds) {
    if (!state.typing.has_value()) {
        return std::nullopt;
    }
    if (holdSeconds <= 0.0 || nowSeconds - state.typing->lastEventSeconds >= holdSeconds) {
        state.typing.reset();
        return std::nullopt;
    }
    return state.typing->userId;
}

void ClearTypingFor(TickerState& state, const UserId userId) {
    if (state.typing.has_value() && state.typing->userId == userId) {
        state.typing.reset();
    }
}

void NoteTyping(
    TypingPresenceState& state,
    const UserId userId,
    std::string draft,
    const double nowSeconds) {
    if (userId == 0 || !std::isfinite(nowSeconds)) {
        return;
    }

    const auto existing = std::find_if(state.entries.begin(), state.entries.end(), [userId](const TypingPresence& entry) {
        return entry.userId == userId;
    });
    if (existing == state.entries.end()) {
        state.entries.push_back({userId, std::move(draft), nowSeconds});
    } else {
        existing->draft = std::move(draft);
        existing->lastEventSeconds = nowSeconds;
    }

    // A new typer joins the rotation after the currently displayed user's
    // dwell; it never steals the indicator instantly.
    if (!state.displayedUserId.has_value()) {
        state.displayedUserId = userId;
        state.displayedSinceSeconds = nowSeconds;
    }
}

std::optional<TypingPresence> CurrentTypingPresence(
    TypingPresenceState& state,
    const double nowSeconds,
    const double staleSeconds,
    const double dwellSeconds) {
    if (!std::isfinite(nowSeconds) || staleSeconds <= 0.0) {
        state.entries.clear();
        state.displayedUserId.reset();
        return std::nullopt;
    }

    state.entries.erase(
        std::remove_if(state.entries.begin(), state.entries.end(), [nowSeconds, staleSeconds](const TypingPresence& entry) {
            return nowSeconds - entry.lastEventSeconds >= staleSeconds;
        }),
        state.entries.end());
    if (state.entries.empty()) {
        state.displayedUserId.reset();
        return std::nullopt;
    }

    const auto current = std::find_if(
        state.entries.begin(), state.entries.end(), [&state](const TypingPresence& entry) {
            return state.displayedUserId.has_value() && entry.userId == state.displayedUserId.value();
        });
    if (current == state.entries.end()) {
        const auto newest = std::max_element(
            state.entries.begin(), state.entries.end(), [](const TypingPresence& left, const TypingPresence& right) {
                return left.lastEventSeconds < right.lastEventSeconds;
            });
        state.displayedUserId = newest->userId;
        state.displayedSinceSeconds = nowSeconds;
        return *newest;
    }

    if (state.entries.size() > 1 && dwellSeconds > 0.0 &&
        nowSeconds - state.displayedSinceSeconds >= dwellSeconds) {
        auto next = std::next(current);
        if (next == state.entries.end()) {
            next = state.entries.begin();
        }
        state.displayedUserId = next->userId;
        state.displayedSinceSeconds = nowSeconds;
        return *next;
    }
    return *current;
}

void ClearTypingFor(TypingPresenceState& state, const UserId userId) {
    state.entries.erase(
        std::remove_if(state.entries.begin(), state.entries.end(), [userId](const TypingPresence& entry) {
            return entry.userId == userId;
        }),
        state.entries.end());
    if (state.displayedUserId.has_value() && state.displayedUserId.value() == userId) {
        state.displayedUserId.reset();
    }
}

} // namespace message_ticker
