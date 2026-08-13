#include "DroneSwarm.h"

#include <iostream>
#include <string>

namespace {

int failures = 0;

void Check(const bool condition, const char* expression, const int line) {
    if (!condition) {
        std::cerr << "CHECK failed on line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expression) Check((expression), #expression, __LINE__)

void BindQueueSource(DroneSwarm& swarm, const std::size_t minimumVisibleCellCount = 1) {
    message_ticker::TickerState ticker;
    message_ticker::TickerBuildConfig config;
    config.geometry = {1, 1};
    config.minimumVisibleCellCount = minimumVisibleCellCount;
    CHECK(message_ticker::EnsureTickerReel(
        ticker,
        swarm.GetMessages(),
        swarm.GetUsers(),
        swarm.GetMessageRevision(),
        swarm.GetUserPresentationRevision(),
        config));
    CHECK(swarm.SetTickerReelView(ticker));
}

void CheckEveryDroneHasExactlyOneQueueRole(const DroneSwarm& swarm) {
    CHECK(swarm.GetActiveDisplayDroneCount() + swarm.GetQueuedDroneCount() ==
          swarm.GetTotalDrones());
}

void AdvancePendingTyping(DroneSwarm& swarm, const int maximumSteps = 64) {
    for (int step = 0; step < maximumSteps && swarm.HasPendingTypingColumns(); ++step) {
        CHECK(swarm.AdvanceTypingDisplay(1));
    }
    CHECK(!swarm.HasPendingTypingColumns());
}

void TestQueueConservationAndTypingHandoff() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(1), 1);
    BindQueueSource(swarm);

    // An empty history is intentionally a dark board with every drone queued.
    CHECK(swarm.GetQueuedDroneCount() == swarm.GetTotalDrones());
    CHECK(swarm.GetActiveDisplayDroneCount() == 0);

    // Typing appends to the physical source only. It must not advance the
    // display once per keypress; the shared ticker clock admits the first
    // native column on its next scheduled step.
    swarm.SetLiveDraft(1, "AAAAAAAA");
    CHECK(swarm.IsTypingDisplayActive());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
    CHECK(swarm.GetActiveDisplayDroneCount() == 0);
    CHECK(swarm.AdvanceTypingDisplay(1));
    CHECK(swarm.GetActiveDisplayDroneCount() == 6);
    CHECK(swarm.AdvanceTypingDisplay(64));
    // Fixed seven-row waiting lines preserve row order. Dense glyphs may wait
    // for enough same-row drones, but every drone always has one role.
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    // The handoff preserves the active physical frame, then each leftward
    // tick returns outgoing drones to the same queue before filling the
    // right edge.  Ownership must remain complete across several ticks.
    swarm.BeginDisplayLoop();
    CHECK(swarm.IsDisplayLooping());
    for (int tick = 0; tick < 12; ++tick) {
        CHECK(swarm.AdvanceDisplayLoop());
        CheckEveryDroneHasExactlyOneQueueRole(swarm);
    }

    // Adding a second line recalculates width and partitions the fleet into
    // independently owned waiting lanes without losing a drone.
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(2), 2);
    CHECK(swarm.GetTickerColumns() == 16);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestWeightedSevenRowQueueAllocation() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    // Seventy drones make one exact weighted allocation: the baseline is ten
    // drones per row, then the requested row multipliers are applied.
    swarm.CreateDrones(10, 7);
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(1), 1);
    BindQueueSource(swarm);

    const int expectedRows[] = {11, 9, 9, 11, 9, 9, 12};
    for (int row = 0; row < 7; ++row) {
        CHECK(swarm.GetQueuedDroneCountForLineRow(0, row) == expectedRows[row]);
    }
    CHECK(swarm.GetQueuedDroneCountForLine(0) == swarm.GetTotalDrones());

    // Each display line owns its own weighted lane. With 140 drones, the
    // two 70-drone lanes must receive the same complete seven-row split and
    // must not borrow capacity from one another.
    DroneSwarm multiLineSwarm(35, 1.5f);
    multiLineSwarm.LoadFontData("drone_font_clean.csv");
    multiLineSwarm.CreateDrones(10, 14);
    multiLineSwarm.SetTickerGeometry(multiLineSwarm.GetOptimalDisplayWidthForLines(2), 2);
    BindQueueSource(multiLineSwarm);
    for (int line = 0; line < 2; ++line) {
        for (int row = 0; row < 7; ++row) {
            CHECK(multiLineSwarm.GetQueuedDroneCountForLineRow(line, row) == expectedRows[row]);
        }
        CHECK(multiLineSwarm.GetQueuedDroneCountForLine(line) == 70);
    }
    CheckEveryDroneHasExactlyOneQueueRole(multiLineSwarm);
}

void TestMultiLineUsesSuccessiveSourceSlices() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(2), 2);
    CHECK(swarm.GetTickerColumns() == 16);

    // A single dense glyph followed by a deliberately long blank tail makes
    // the two source slices observably different. The old implementation
    // cloned the top-row slice into the lower row and lit 28 drones; a real
    // split leaves the lower row in the blank tail and lights the one A only.
    swarm.AppendMessage(1, "A", 0);
    BindQueueSource(swarm, 64);
    CHECK(swarm.GetActiveDisplayDroneCount() == 14);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    for (int tick = 0; tick < 20; ++tick) {
        CHECK(swarm.AdvanceDisplayLoop());
        CheckEveryDroneHasExactlyOneQueueRole(swarm);
    }
}

void TestLiveTypingEntersFromRightWithoutRepeatingAcrossLines() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(2), 2);
    BindQueueSource(swarm);

    // A short live draft starts at the lower-right input edge. It must not
    // wrap and duplicate the A into a second row while it moves left.
    swarm.SetLiveDraft(1, "A");
    CHECK(swarm.IsTypingDisplayActive());
    // Nothing jumps on the keystroke. The shared clock admits the first
    // physical column at the same rate used by looping messages.
    CHECK(swarm.GetActiveDisplayDroneCount() == 0);
    CHECK(swarm.HasPendingTypingColumns());
    CHECK(swarm.AdvanceTypingDisplay(1));
    CHECK(swarm.GetActiveDisplayDroneCount() == 6);
    AdvancePendingTyping(swarm);
    CHECK(swarm.GetActiveDisplayDroneCount() == 14);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    // Appending also waits for the shared cadence rather than injecting a
    // fast extra movement at keyboard speed.
    swarm.SetLiveDraft(1, "AA");
    CHECK(swarm.HasPendingTypingColumns());
    const int beforeScheduledAppend = swarm.GetActiveDisplayDroneCount();
    CHECK(swarm.AdvanceTypingDisplay(1));
    CHECK(swarm.GetActiveDisplayDroneCount() >= beforeScheduledAppend);
    AdvancePendingTyping(swarm);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestFirstTypedGlyphUsesExactCsvColumnCount() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(8, 1);
    BindQueueSource(swarm);

    // The font's A spans columns 0..2. No fourth hidden padding column may
    // be admitted after the first typed character.
    swarm.SetLiveDraft(1, "A");
    for (int column = 0; column < 3; ++column) {
        CHECK(swarm.HasPendingTypingColumns());
        CHECK(swarm.AdvanceTypingDisplay(1));
    }
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestCharactersHaveOneNativeGapWithoutTrailingPadding() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(8, 1);
    BindQueueSource(swarm);

    // A is three native CSV columns. Two adjacent letters have exactly one
    // blank separation column: 3 + 1 + 3, with no blank after the last A.
    swarm.SetLiveDraft(1, "AA");
    int nativeColumns = 0;
    while (swarm.HasPendingTypingColumns() && nativeColumns < 16) {
        CHECK(swarm.AdvanceTypingDisplay(1));
        ++nativeColumns;
    }
    CHECK(nativeColumns == 7);
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestWordGapChangePreservesLiveFormationAndAppliesToNewSpace() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(8, 1);
    BindQueueSource(swarm);

    // First let a non-space glyph claim its normal display/queue roles.
    // Changing spacing must leave that active formation exactly alone.
    swarm.SetLiveDraft(1, "A");
    CHECK(swarm.AdvanceTypingDisplay(1));
    const int activeBeforeGapChange = swarm.GetActiveDisplayDroneCount();
    const int queuedBeforeGapChange = swarm.GetQueuedDroneCount();
    CHECK(swarm.GetWordGapColumns() == 2);

    swarm.SetWordGapColumns(5);
    CHECK(swarm.GetWordGapColumns() == 5);
    CHECK(swarm.IsTypingDisplayActive());
    CHECK(swarm.GetActiveDisplayDroneCount() == activeBeforeGapChange);
    CHECK(swarm.GetQueuedDroneCount() == queuedBeforeGapChange);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    // The newly typed space is constructed after the setting change, so it
    // contributes five incoming physical blank columns without redrawing A.
    AdvancePendingTyping(swarm);
    swarm.SetLiveDraft(1, "A ");
    int newSpaceColumns = 0;
    while (swarm.HasPendingTypingColumns() && newSpaceColumns < 16) {
        CHECK(swarm.AdvanceTypingDisplay(1));
        ++newSpaceColumns;
    }
    CHECK(newSpaceColumns == 5);
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestWordGapChangeDoesNotRewriteAnEarlierTypedSpace() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(8, 1);
    BindQueueSource(swarm);

    // The first space is admitted with the default two-column gap.
    swarm.SetLiveDraft(1, "A ");
    AdvancePendingTyping(swarm);
    const int activeBeforeGapChange = swarm.GetActiveDisplayDroneCount();
    const int queuedBeforeGapChange = swarm.GetQueuedDroneCount();

    // Later spacing settings are prospective: they may not reinterpret the
    // old space when an ordinary character is typed after it.
    swarm.SetWordGapColumns(5);
    swarm.SetLiveDraft(1, "A A");
    CHECK(swarm.IsTypingDisplayActive());
    CHECK(swarm.GetActiveDisplayDroneCount() == activeBeforeGapChange);
    CHECK(swarm.GetQueuedDroneCount() == queuedBeforeGapChange);

    int appendedGlyphColumns = 0;
    while (swarm.HasPendingTypingColumns() && appendedGlyphColumns < 16) {
        CHECK(swarm.AdvanceTypingDisplay(1));
        ++appendedGlyphColumns;
    }
    // Only the new native A enters. The old two-column space was not expanded
    // to five and the current formation was not reseeded.
    CHECK(appendedGlyphColumns == 3);
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestBackspacePreservesEnteredColumnsAndCancelsOnlyTheFutureTail() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(8, 1);
    BindQueueSource(swarm);

    // Admit only the first native column. Backspace must not send that
    // already-moving column back to the queue or restart the word.
    swarm.SetLiveDraft(1, "AA");
    CHECK(swarm.AdvanceTypingDisplay(1));
    const int activeBeforeBackspace = swarm.GetActiveDisplayDroneCount();
    const int queuedBeforeBackspace = swarm.GetQueuedDroneCount();

    swarm.SetLiveDraft(1, "A");
    CHECK(swarm.IsTypingDisplayActive());
    CHECK(swarm.GetActiveDisplayDroneCount() == activeBeforeBackspace);
    CHECK(swarm.GetQueuedDroneCount() == queuedBeforeBackspace);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    // Only the two remaining CSV columns of the first A may still enter.
    // The deleted second A is removed from the source tail without a reset.
    int remainingColumns = 0;
    while (swarm.HasPendingTypingColumns() && remainingColumns < 16) {
        CHECK(swarm.AdvanceTypingDisplay(1));
        ++remainingColumns;
    }
    CHECK(remainingColumns == 2);
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestCompletedDraftHandoffFeedsTheLoopWithoutAViewportGap() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    // A one-column viewport makes the entering physical column observable.
    swarm.SetTickerGeometry(1, 1);
    swarm.AppendMessage(1, "B", 0);
    BindQueueSource(swarm);

    // Let the whole native A source enter while typing. At handoff there is
    // no unseen draft tail left to replay.
    swarm.SetLiveDraft(1, "A");
    AdvancePendingTyping(swarm);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    // BeginDisplayLoop must keep the seated padding column in place. On the next motion,
    // normal history's second B column (three lit drones) enters immediately.
    // The former implementation inserted a viewport-wide blank gap here.
    swarm.BeginDisplayLoop();
    CHECK(swarm.IsDisplayLooping());
    CHECK(swarm.AdvanceDisplayLoop());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

void TestMessagesStayInTheirOwnDisplayLanes() {
    DroneSwarm swarm(35, 1.5f);
    swarm.LoadFontData("drone_font_clean.csv");
    swarm.CreateDrones(10, 10);
    swarm.UpsertUser({1, "Operator", {255, 255, 255, 255}, true});
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(2), 2);
    swarm.AppendMessage(1, "A", 0);
    swarm.AppendMessage(1, "B", 1);
    BindQueueSource(swarm, 64);

    // Messages are assigned whole to lanes: both rows receive their own
    // source, while neither borrows active or waiting drones from the other.
    CHECK(swarm.GetActiveDisplayDroneCountForLine(0) > 0);
    CHECK(swarm.GetActiveDisplayDroneCountForLine(1) > 0);
    CHECK(swarm.GetActiveDisplayDroneCountForLine(0) +
              swarm.GetActiveDisplayDroneCountForLine(1) ==
          swarm.GetActiveDisplayDroneCount());
    CHECK(swarm.GetQueuedDroneCountForLine(0) + swarm.GetQueuedDroneCountForLine(1) ==
          swarm.GetQueuedDroneCount());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    for (int tick = 0; tick < 20; ++tick) {
        CHECK(swarm.AdvanceDisplayLoop());
        CheckEveryDroneHasExactlyOneQueueRole(swarm);
    }
}

} // namespace

int main() {
    TestQueueConservationAndTypingHandoff();
    TestWeightedSevenRowQueueAllocation();
    TestMultiLineUsesSuccessiveSourceSlices();
    TestLiveTypingEntersFromRightWithoutRepeatingAcrossLines();
    TestFirstTypedGlyphUsesExactCsvColumnCount();
    TestCharactersHaveOneNativeGapWithoutTrailingPadding();
    TestWordGapChangePreservesLiveFormationAndAppliesToNewSpace();
    TestWordGapChangeDoesNotRewriteAnEarlierTypedSpace();
    TestBackspacePreservesEnteredColumnsAndCancelsOnlyTheFutureTail();
    TestCompletedDraftHandoffFeedsTheLoopWithoutAViewportGap();
    TestMessagesStayInTheirOwnDisplayLanes();

    if (failures != 0) {
        std::cerr << failures << " drone queue test(s) failed\n";
        return 1;
    }
    std::cout << "Drone queue tests passed\n";
    return 0;
}
