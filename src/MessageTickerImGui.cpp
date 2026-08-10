#include "MessageTickerImGui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <string>

namespace message_ticker {
namespace {

ImU32 ToImGuiColorU32(const Rgba8 color) {
    return IM_COL32(color.r, color.g, color.b, color.a);
}

ImU32 CellColor(const ReelCell& cell) {
    return cell.hasMessageColor ? ToImGuiColorU32(cell.color) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
}

} // namespace

ImGuiTickerLayout MeasureMessageTicker(
    ImFont* const monospaceFont,
    const float fontSize,
    const std::size_t lineCount,
    const float requestedWidth) {
    IM_ASSERT(monospaceFont != nullptr);
    IM_ASSERT(fontSize > 0.0f);

    const ImGuiStyle& style = ImGui::GetStyle();
    const float outerWidth = requestedWidth > 0.0f ? requestedWidth : ImGui::GetContentRegionAvail().x;
    const float innerWidth = std::max(1.0f, outerWidth - style.WindowPadding.x * 2.0f);
    const float characterWidth = std::max(
        1.0f,
        monospaceFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "M").x);
    const float lineHeight = std::max(
        1.0f,
        monospaceFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "M").y + style.ItemSpacing.y);
    const std::size_t normalizedLines = std::max<std::size_t>(1, lineCount);
    const std::size_t charsPerLine = std::max<std::size_t>(
        1,
        static_cast<std::size_t>(std::floor(innerWidth / characterWidth)));

    return {
        {charsPerLine, normalizedLines},
        monospaceFont,
        fontSize,
        characterWidth,
        lineHeight,
        outerWidth,
        innerWidth,
        lineHeight * static_cast<float>(normalizedLines) + style.WindowPadding.y * 2.0f,
    };
}

void DrawMessageTickerReel(const TickerState& state, const ImGuiTickerLayout& layout) {
    const ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    const bool visible = ImGui::BeginChild(
        "MessageTickerReel",
        ImVec2(layout.outerWidth, layout.outerHeight),
        ImGuiChildFlags_Borders,
        windowFlags);

    if (visible) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 clipMax(
            origin.x + std::min(layout.innerWidth, ImGui::GetContentRegionAvail().x),
            origin.y + layout.lineHeight * static_cast<float>(layout.geometry.lineCount));
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->PushClipRect(origin, clipMax, true);

        if (!state.reel.cells.empty()) {
            std::string run;
            run.reserve(layout.geometry.charsPerLine);
            for (std::size_t line = 0; line < layout.geometry.lineCount; ++line) {
                std::size_t column = 0;
                while (column < layout.geometry.charsPerLine) {
                    const std::size_t visibleIndex = line * layout.geometry.charsPerLine + column;
                    const ImU32 color = CellColor(VisibleCellAt(state, visibleIndex));
                    const std::size_t runStart = column;
                    run.clear();

                    do {
                        const ReelCell& cell = VisibleCellAt(
                            state, line * layout.geometry.charsPerLine + column);
                        if (CellColor(cell) != color) {
                            break;
                        }
                        run.push_back(cell.character);
                        ++column;
                    } while (column < layout.geometry.charsPerLine);

                    const ImVec2 position(
                        origin.x + static_cast<float>(runStart) * layout.characterWidth,
                        origin.y + static_cast<float>(line) * layout.lineHeight);
                    drawList->AddText(
                        layout.font,
                        layout.fontSize,
                        position,
                        color,
                        run.data(),
                        run.data() + run.size());
                }
            }
        }

        drawList->PopClipRect();
        ImGui::Dummy(ImVec2(
            layout.innerWidth,
            layout.lineHeight * static_cast<float>(layout.geometry.lineCount)));
    }

    ImGui::EndChild();
}

bool IsAsciiMonospace(ImFont* const font, const float fontSize) {
    if (font == nullptr || fontSize <= 0.0f) {
        return false;
    }

    constexpr std::array<char, 7> glyphs{' ', 'I', 'M', 'W', '0', ':', 'x'};
    float reference = -1.0f;
    for (const char glyph : glyphs) {
        const char text[] = {glyph, '\0'};
        const float width = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text).x;
        if (reference < 0.0f) {
            reference = width;
        } else if (std::fabs(width - reference) > 0.01f) {
            return false;
        }
    }
    return true;
}

ImVec4 ToImGuiColor(const Rgba8 color) {
    constexpr float kChannel = 1.0f / 255.0f;
    return {
        static_cast<float>(color.r) * kChannel,
        static_cast<float>(color.g) * kChannel,
        static_cast<float>(color.b) * kChannel,
        static_cast<float>(color.a) * kChannel,
    };
}

} // namespace message_ticker
