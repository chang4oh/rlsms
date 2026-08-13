#include "DroneDisplayLayout.h"

#include <algorithm>
#include <limits>

namespace drone_display {

DroneDisplayLayout CalculateDroneDisplayLayout(
    const std::size_t totalDroneCount,
    const std::size_t requestedLineCount) {
    DroneDisplayLayout layout;
    layout.totalDroneCount = totalDroneCount;
    layout.lineCount = std::max<std::size_t>(1, requestedLineCount);

    // Avoid overflowing 3 * lineCount for an unrealistically large requested
    // line count.  In that case not even one three-drone column fits.
    if (layout.lineCount <=
        std::numeric_limits<std::size_t>::max() / kAverageDronesPerDisplayColumn) {
        const std::size_t dronesPerLineColumn =
            kAverageDronesPerDisplayColumn * layout.lineCount;
        layout.columnsPerLine = totalDroneCount / dronesPerLineColumn;
        // The quotient guarantees this multiplication is no larger than the
        // original total count divided by the per-column average.
        layout.totalVisibleColumns = layout.columnsPerLine * layout.lineCount;
    }

    // Division plus a remainder avoids overflow in the usual (count + 6) / 7
    // ceiling-division expression.
    layout.queueColumns = totalDroneCount / kDronesPerQueueColumn;
    if (totalDroneCount % kDronesPerQueueColumn != 0) {
        ++layout.queueColumns;
    }
    return layout;
}

std::size_t CalculateCompactAutoFitColumns(const std::size_t availableColumns) {
    if (availableColumns == 0) {
        return 0;
    }

    // Decompose first so the multiplication cannot overflow for a theoretical
    // size_t-sized fleet.  This is exactly floor(2 * availableColumns / 3).
    const std::size_t wholeThirds = availableColumns / 3;
    const std::size_t remainder = availableColumns % 3;
    return std::max<std::size_t>(1, wholeThirds * 2 + (remainder * 2) / 3);
}

bool CanReserveCompleteGlyph(
    const std::size_t queuedDroneCount,
    const std::size_t alreadyReservedDroneCount,
    const std::size_t glyphDroneDemand) {
    return alreadyReservedDroneCount <= queuedDroneCount &&
           glyphDroneDemand <= queuedDroneCount - alreadyReservedDroneCount;
}

} // namespace drone_display
