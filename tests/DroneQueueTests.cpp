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

    // Eight dense A glyphs demand more than the average-width board can
    // light.  The queue must still conserve every drone and remain in typing
    // mode rather than making a second hidden pool.
    swarm.SetLiveDraft(1, "AAAAAAAA");
    CHECK(swarm.IsTypingDisplayActive());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
    // The first physical column enters the right edge immediately; the rest
    // of the typed source follows at ticker cadence.
    CHECK(swarm.GetActiveDisplayDroneCount() == 6);
    CHECK(swarm.AdvanceTypingDisplay(64));
    // Seven complete A glyphs consume 7 * 14 = 98 drones.  The eighth is
    // withheld as a complete glyph rather than lighting its inexpensive
    // middle column with the two remaining drones.
    CHECK(swarm.GetActiveDisplayDroneCount() == 98);
    CHECK(swarm.GetQueuedDroneCount() == 2);

    // The handoff preserves the active physical frame, then each leftward
    // tick returns outgoing drones to the same queue before filling the
    // right edge.  Ownership must remain complete across several ticks.
    swarm.BeginDisplayLoop();
    CHECK(swarm.IsDisplayLooping());
    for (int tick = 0; tick < 12; ++tick) {
        CHECK(swarm.AdvanceDisplayLoop());
        CheckEveryDroneHasExactlyOneQueueRole(swarm);
    }

    // Adding a second line recalculates width, reseeds one shared queue, and
    // retains the same no-lost/no-duplicate ownership guarantee.
    swarm.SetTickerGeometry(swarm.GetOptimalDisplayWidthForLines(2), 2);
    CHECK(swarm.GetTickerColumns() == 16);
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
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
    // The first A column (six lit drones) has entered at the lower-right
    // edge. The remaining native CSV columns arrive on subsequent steps.
    CHECK(swarm.GetActiveDisplayDroneCount() == 6);
    CHECK(swarm.HasPendingTypingColumns());
    CHECK(swarm.AdvanceTypingDisplay(3));
    CHECK(swarm.GetActiveDisplayDroneCount() == 14);
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);

    // Appending retains the earlier A and inserts the new A's first physical
    // column at the right edge, pushing the current word left as a ticker.
    swarm.SetLiveDraft(1, "AA");
    CHECK(swarm.GetActiveDisplayDroneCount() == 20);
    CHECK(swarm.HasPendingTypingColumns());
    CHECK(swarm.AdvanceTypingDisplay(3));
    CHECK(swarm.GetActiveDisplayDroneCount() == 28);
    CHECK(!swarm.HasPendingTypingColumns());
    CheckEveryDroneHasExactlyOneQueueRole(swarm);
}

} // namespace

int main() {
    TestQueueConservationAndTypingHandoff();
    TestMultiLineUsesSuccessiveSourceSlices();
    TestLiveTypingEntersFromRightWithoutRepeatingAcrossLines();

    if (failures != 0) {
        std::cerr << failures << " drone queue test(s) failed\n";
        return 1;
    }
    std::cout << "Drone queue tests passed\n";
    return 0;
}
