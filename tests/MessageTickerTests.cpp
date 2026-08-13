#include "MessageTicker.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(const bool condition, const char* expression, const int line) {
    if (!condition) {
        std::cerr << "CHECK failed on line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expression) Check((expression), #expression, __LINE__)

message_ticker::ChatMessage Message(
    const message_ticker::MessageId id,
    const message_ticker::UserId author,
    std::string text,
    const std::int64_t time,
    const std::uint64_t sequence) {
    return {id, author, std::move(text), time, sequence};
}

std::vector<message_ticker::MessageId> Ids(const std::vector<message_ticker::MessageRef>& messages) {
    std::vector<message_ticker::MessageId> ids;
    ids.reserve(messages.size());
    for (const auto message : messages) {
        ids.push_back(message.get().id);
    }
    return ids;
}

std::string ReelText(const message_ticker::TickerReel& reel) {
    std::string text;
    text.reserve(reel.cells.size());
    for (const auto& cell : reel.cells) {
        text.push_back(cell.character);
    }
    return text;
}

std::size_t CountSubstring(const std::string& text, const std::string& needle) {
    if (needle.empty()) {
        return 0;
    }
    std::size_t count = 0;
    for (std::size_t position = text.find(needle); position != std::string::npos;
         position = text.find(needle, position + needle.size())) {
        ++count;
    }
    return count;
}

void TestSelection() {
    const std::vector<message_ticker::ChatMessage> history{
        Message(4, 2, "late B", 400, 4),
        Message(1, 1, "early A", 100, 1),
        Message(3, 1, "late A", 300, 3),
        Message(2, 2, "early B", 200, 2),
    };

    message_ticker::TickerSelection global;
    global.mode = message_ticker::TickerMode::Global;
    global.globalCount = 3;
    CHECK(Ids(message_ticker::SelectMessagesForTicker(history, global)) ==
          std::vector<message_ticker::MessageId>({2, 3, 4}));

    message_ticker::TickerSelection perUser;
    perUser.mode = message_ticker::TickerMode::PerUser;
    perUser.perUserCount = 1;
    CHECK(Ids(message_ticker::SelectMessagesForTicker(history, perUser)) ==
          std::vector<message_ticker::MessageId>({3, 4}));

    message_ticker::TickerSelection specific;
    specific.mode = message_ticker::TickerMode::SpecificUsers;
    specific.globalCount = 2;
    specific.specificUserIds = {1, 1, 999};
    CHECK(Ids(message_ticker::SelectMessagesForTicker(history, specific)) ==
          std::vector<message_ticker::MessageId>({1, 3}));

    specific.specificUserIds.clear();
    CHECK(message_ticker::SelectMessagesForTicker(history, specific).empty());

    const std::vector<message_ticker::ChatMessage> ties{
        Message(10, 1, "sequence 2", 100, 2),
        Message(9, 1, "sequence 1", 100, 1),
        Message(8, 1, "same sequence lower id", 100, 1),
    };
    global.globalCount = 3;
    CHECK(Ids(message_ticker::SelectMessagesForTicker(ties, global)) ==
          std::vector<message_ticker::MessageId>({8, 9, 10}));
}

void TestReelInvariantAndCache() {
    const std::vector<message_ticker::UserProfile> users{
        {1, "Ada", {10, 200, 150, 255}},
    };
    const std::vector<message_ticker::ChatMessage> messages{
        Message(1, 1, "hello", 100, 1),
    };
    message_ticker::TickerSelection selection;
    selection.globalCount = 1;
    const auto selected = message_ticker::SelectMessagesForTicker(messages, selection);
    const message_ticker::ReelGeometry geometry{40, 2};
    const auto reel = message_ticker::BuildTickerReel(selected, users, geometry, 3);
    const std::size_t visible = geometry.charsPerLine * geometry.lineCount;
    CHECK(reel.cells.size() > visible);

    const std::string reelText = ReelText(reel);
    CHECK(CountSubstring(reelText, "ADA: hello") == 1);
    const std::size_t endOfContent = std::string("ADA: hello").size() + 3;
    CHECK(std::all_of(
        reel.cells.begin() + static_cast<std::ptrdiff_t>(endOfContent), reel.cells.end(),
        [](const message_ticker::ReelCell& cell) { return cell.character == ' ' && !cell.hasMessageColor; }));

    // A second renderer (the CSV-driven drone grid) may expose a larger
    // window than ImGui. It receives the same blank-only protection without
    // changing the ImGui geometry.
    const auto physicalReel = message_ticker::BuildTickerReel(selected, users, {10, 1}, 3, "Waiting", 64);
    CHECK(physicalReel.cells.size() > 64);
    CHECK(CountSubstring(ReelText(physicalReel), "ADA: hello") == 1);

    for (std::size_t offset = 0; offset < reel.cells.size(); ++offset) {
        std::set<std::size_t> windowIndices;
        for (std::size_t index = 0; index < visible; ++index) {
            windowIndices.insert((offset + index) % reel.cells.size());
        }
        CHECK(windowIndices.size() == visible);
    }

    message_ticker::TickerState state;
    message_ticker::TickerBuildConfig config;
    config.selection = selection;
    config.geometry = {10, 2};
    config.gapCharacters = 2;
    CHECK(message_ticker::EnsureTickerReel(state, messages, users, 1, 1, config));
    const std::uint64_t firstReelRevision = state.reelRevision;
    CHECK(!message_ticker::EnsureTickerReel(state, messages, users, 1, 1, config));
    CHECK(state.reelRevision == firstReelRevision);
    CHECK(message_ticker::EnsureTickerReel(state, messages, users, 2, 1, config));
    CHECK(state.reelRevision == firstReelRevision + 1);
    config.geometry.lineCount = 3;
    CHECK(message_ticker::EnsureTickerReel(state, messages, users, 2, 1, config));

    // The ticker can conserve character stations by omitting author names,
    // without changing the underlying message or ordinary history data.
    CHECK(!config.showAuthorNames);
    CHECK(CountSubstring(ReelText(state.reel), "ADA:") == 0);
    CHECK(CountSubstring(ReelText(state.reel), "hello") == 1);
    config.showAuthorNames = true;
    CHECK(message_ticker::EnsureTickerReel(state, messages, users, 2, 1, config));
    CHECK(CountSubstring(ReelText(state.reel), "ADA: hello") == 1);
    config.showAuthorNames = false;
    CHECK(message_ticker::EnsureTickerReel(state, messages, users, 2, 1, config));
}

void TestFrameRateIndependentTimingAndTyping() {
    const std::vector<message_ticker::UserProfile> users{
        {1, "Ada", {255, 255, 255, 255}},
    };
    const std::vector<message_ticker::ChatMessage> messages{
        Message(1, 1, "one", 1, 1),
    };
    message_ticker::TickerBuildConfig config;
    config.geometry = {12, 1};
    config.gapCharacters = 2;

    message_ticker::TickerState oneSecond;
    message_ticker::TickerState sixtyFrames;
    CHECK(message_ticker::EnsureTickerReel(oneSecond, messages, users, 1, 1, config));
    CHECK(message_ticker::EnsureTickerReel(sixtyFrames, messages, users, 1, 1, config));

    const message_ticker::TickerMotion motion{2, 0.1, false};
    message_ticker::AdvanceTicker(oneSecond, 1.0, motion);
    for (int frame = 0; frame < 60; ++frame) {
        message_ticker::AdvanceTicker(sixtyFrames, 1.0 / 60.0, motion);
    }
    CHECK(oneSecond.offset == sixtyFrames.offset);
    CHECK(std::fabs(oneSecond.tickAccumulatorSeconds - sixtyFrames.tickAccumulatorSeconds) < 1.0e-6);

    const std::size_t offsetBeforeTyping = oneSecond.offset;
    message_ticker::NoteTyping(oneSecond, 1, 0.0);
    CHECK(message_ticker::CurrentTypingUser(oneSecond, 0.89, 0.9) == std::optional<message_ticker::UserId>(1));
    message_ticker::NoteTyping(oneSecond, 2, 0.5);
    CHECK(message_ticker::CurrentTypingUser(oneSecond, 1.39, 0.9) == std::optional<message_ticker::UserId>(2));
    CHECK(!message_ticker::CurrentTypingUser(oneSecond, 1.41, 0.9).has_value());
    CHECK(oneSecond.offset == offsetBeforeTyping);

    message_ticker::TypingPresenceState presence;
    message_ticker::NoteTyping(presence, 1, "first draft", 0.0);
    message_ticker::NoteTyping(presence, 2, "second draft", 0.3);
    const auto firstPresence = message_ticker::CurrentTypingPresence(presence, 0.9, 2.5, 1.0);
    CHECK(firstPresence.has_value() && firstPresence->userId == 1);
    CHECK(firstPresence.has_value() && firstPresence->draft == "first draft");

    const auto secondPresence = message_ticker::CurrentTypingPresence(presence, 1.1, 2.5, 1.0);
    CHECK(secondPresence.has_value() && secondPresence->userId == 2);
    message_ticker::NoteTyping(presence, 1, "first draft updated", 1.3);
    const auto rotatedPresence = message_ticker::CurrentTypingPresence(presence, 2.2, 2.5, 1.0);
    CHECK(rotatedPresence.has_value() && rotatedPresence->userId == 1);
    message_ticker::ClearTypingFor(presence, 1);
    const auto afterClear = message_ticker::CurrentTypingPresence(presence, 2.3, 2.5, 1.0);
    CHECK(afterClear.has_value() && afterClear->userId == 2);
    CHECK(!message_ticker::CurrentTypingPresence(presence, 3.9, 2.5, 1.0).has_value());
    CHECK(oneSecond.offset == offsetBeforeTyping);
}

} // namespace

int main() {
    TestSelection();
    TestReelInvariantAndCache();
    TestFrameRateIndependentTimingAndTyping();

    if (failures != 0) {
        std::cerr << failures << " ticker test(s) failed\n";
        return 1;
    }
    std::cout << "Message ticker core tests passed\n";
    return 0;
}
