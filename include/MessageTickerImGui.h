#pragma once

#include "MessageTicker.h"

#include "imgui.h"

#include <cstddef>

namespace message_ticker {

// Measured from an explicitly supplied monospace font. `geometry` is fed back
// into TickerBuildConfig, making window/font geometry a cache invalidator.
struct ImGuiTickerLayout {
    ReelGeometry geometry{};
    ImFont* font = nullptr;
    float fontSize = 0.0f;
    float characterWidth = 0.0f;
    float lineHeight = 0.0f;
    float outerWidth = 0.0f;
    float innerWidth = 0.0f;
    float outerHeight = 0.0f;
};

ImGuiTickerLayout MeasureMessageTicker(
    ImFont* monospaceFont,
    float fontSize,
    std::size_t lineCount,
    float requestedWidth = 0.0f);

// Draws contiguous same-color runs with ImDrawList::AddText. It only reads the
// cached circular reel through VisibleCellAt() and never rebuilds it.
void DrawMessageTickerReel(const TickerState& state, const ImGuiTickerLayout& layout);

bool IsAsciiMonospace(ImFont* font, float fontSize);
ImVec4 ToImGuiColor(Rgba8 color);

} // namespace message_ticker
