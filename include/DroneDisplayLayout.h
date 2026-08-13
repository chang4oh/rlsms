#pragma once

#include <cstddef>

// Pure capacity math for the physical drone display.  This header deliberately
// has no Raylib, rendering, or scene dependencies so both the UI and swarm
// simulation can agree on the same layout limits.
namespace drone_display {

// A physical queue column stacks drones seven high, matching the source CSV.
inline constexpr std::size_t kDronesPerQueueColumn = 7;

// The CSV averages roughly three drones for every character/display column.
inline constexpr std::size_t kAverageDronesPerDisplayColumn = 3;

struct DroneDisplayLayout {
    std::size_t totalDroneCount = 0;
    // Always at least one: callers may pass zero while a line-count UI is
    // being initialized or reset.
    std::size_t lineCount = 1;
    // Native seven-high CSV display columns available on each line.
    std::size_t columnsPerLine = 0;
    // All display columns across every active line.
    std::size_t totalVisibleColumns = 0;
    // Seven-high columns required to hold the complete drone queue.
    std::size_t queueColumns = 0;
};

// Calculates a conservative capacity from the total fleet size.  `lineCount`
// is clamped to one or more lines.  A display column costs the CSV-derived
// average of three drones, so columns per line are:
// floor(totalDroneCount / (3 * lineCount)).
DroneDisplayLayout CalculateDroneDisplayLayout(
    std::size_t totalDroneCount,
    std::size_t lineCount);

// Returns the compact automatic viewport width for a computed physical
// capacity.  Auto-fit deliberately reserves one third of the capacity for a
// calmer queue behind the display, so it uses floor(2 * capacity / 3).  A
// non-zero capacity always retains one visible column.
std::size_t CalculateCompactAutoFitColumns(std::size_t availableColumns);

// Capacity planning uses the three-drone average, but each incoming glyph is
// admitted using its exact lit-pixel demand.  This helper keeps the
// reservation test shared and unit-testable: already-reserved drones cannot
// be promised to a second glyph.
bool CanReserveCompleteGlyph(
    std::size_t queuedDroneCount,
    std::size_t alreadyReservedDroneCount,
    std::size_t glyphDroneDemand);

} // namespace drone_display
