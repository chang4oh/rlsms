#pragma once

#include "MessageTicker.h"

#include "imgui.h"

#include <cstddef>

namespace message_ticker {

// Measured from an explicitly supplied monospace font. `geometry` is the
// shared character-station width and line count used by both ImGui and the
// drones. The drone grid derives its physical CSV size from this layout.
struct ImGuiTickerLayout {
    ReelGeometry geometry{};
    ImFont* font = nullptr;
    float fontSize = 0.0f;
    float columnWidth = 0.0f;
    float lineHeight = 0.0f;
    float outerWidth = 0.0f;
    float innerWidth = 0.0f;
    float outerHeight = 0.0f;
};

ImGuiTickerLayout MeasureMessageTicker(
    ImFont* monospaceFont,
    float fontSize,
    ReelGeometry geometry,
    float requestedWidth = 0.0f);

// Draws the pre-laid-out shared display frame. The frame is derived from the
// cached reel, current circular offset, typing presence, and CSV advances; it
// never rebuilds messages or the reel during a draw call.
void DrawMessageTickerFrame(const TickerDisplayFrame& frame, const ImGuiTickerLayout& layout);

bool IsAsciiMonospace(ImFont* font, float fontSize);
ImVec4 ToImGuiColor(Rgba8 color);

} // namespace message_ticker
