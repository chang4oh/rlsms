#include "DroneDisplayLayout.h"

#include <iostream>
#include <limits>

namespace {

int failures = 0;

void Check(const bool condition, const char* expression, const int line) {
    if (!condition) {
        std::cerr << "CHECK failed on line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expression) Check((expression), #expression, __LINE__)

void TestCsvDerivedConstants() {
    CHECK(drone_display::kDronesPerQueueColumn == 7);
    CHECK(drone_display::kAverageDronesPerDisplayColumn == 3);
}

void TestOneHundredDroneCapacityAcrossLines() {
    const auto oneLine = drone_display::CalculateDroneDisplayLayout(100, 1);
    const auto twoLines = drone_display::CalculateDroneDisplayLayout(100, 2);
    const auto threeLines = drone_display::CalculateDroneDisplayLayout(100, 3);

    // floor(100 / (3 * lines)) gives 33, 16, and 11 respectively.
    CHECK(oneLine.columnsPerLine == 33);
    CHECK(twoLines.columnsPerLine == 16);
    CHECK(threeLines.columnsPerLine == 11);

    CHECK(oneLine.totalVisibleColumns == 33);
    CHECK(twoLines.totalVisibleColumns == 32);
    CHECK(threeLines.totalVisibleColumns == 33);

    // ceil(100 / 7) physical seven-high queue columns are needed in every
    // display-line configuration.
    CHECK(oneLine.queueColumns == 15);
    CHECK(twoLines.queueColumns == 15);
    CHECK(threeLines.queueColumns == 15);
}

void TestClampedAndBoundaryInputs() {
    const auto clampedLineCount = drone_display::CalculateDroneDisplayLayout(100, 0);
    CHECK(clampedLineCount.lineCount == 1);
    CHECK(clampedLineCount.columnsPerLine == 33);

    const auto empty = drone_display::CalculateDroneDisplayLayout(0, 3);
    CHECK(empty.columnsPerLine == 0);
    CHECK(empty.totalVisibleColumns == 0);
    CHECK(empty.queueColumns == 0);

    const auto partialQueueColumn = drone_display::CalculateDroneDisplayLayout(8, 1);
    CHECK(partialQueueColumn.queueColumns == 2);

    const auto enormousLineCount = drone_display::CalculateDroneDisplayLayout(
        100, std::numeric_limits<std::size_t>::max());
    CHECK(enormousLineCount.columnsPerLine == 0);
    CHECK(enormousLineCount.totalVisibleColumns == 0);
}

void TestCompactAutoFitLeavesOneThirdForQueues() {
    CHECK(drone_display::CalculateCompactAutoFitColumns(0) == 0);
    // A non-empty display never collapses below a one-column viewport.
    CHECK(drone_display::CalculateCompactAutoFitColumns(1) == 1);
    CHECK(drone_display::CalculateCompactAutoFitColumns(2) == 1);
    CHECK(drone_display::CalculateCompactAutoFitColumns(3) == 2);
    CHECK(drone_display::CalculateCompactAutoFitColumns(33) == 22);
    CHECK(drone_display::CalculateCompactAutoFitColumns(180) == 120);
}

void TestExactGlyphReservations() {
    // `A` is a representative dense 7-high CSV glyph: its physical columns
    // need 6 + 2 + 6 lit drones (the trailing separator is dark).  The
    // three-drone display average must never make us admit half of it.
    constexpr std::size_t kADroneDemand = 14;
    CHECK(drone_display::CanReserveCompleteGlyph(100, 0, kADroneDemand));
    CHECK(!drone_display::CanReserveCompleteGlyph(100, 98, kADroneDemand));
    CHECK(!drone_display::CanReserveCompleteGlyph(5, 6, 0));
    CHECK(drone_display::CanReserveCompleteGlyph(7, 7, 0));
}

} // namespace

int main() {
    TestCsvDerivedConstants();
    TestOneHundredDroneCapacityAcrossLines();
    TestClampedAndBoundaryInputs();
    TestCompactAutoFitLeavesOneThirdForQueues();
    TestExactGlyphReservations();

    if (failures != 0) {
        std::cerr << failures << " drone display layout test(s) failed\n";
        return 1;
    }
    std::cout << "Drone display layout tests passed\n";
    return 0;
}
