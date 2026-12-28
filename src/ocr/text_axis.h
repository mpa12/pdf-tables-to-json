#pragma once
#include "image/quarter_turn.h"
#include <array>
#include <cstddef>
#include <vector>

namespace parsing::text_layer_pdf {
enum class TextAxis { Horizontal, Vertical, Unknown };

struct AxisEvidence {
    TextAxis axis = TextAxis::Unknown;
    size_t components = 0;
    // Components with aligned neighbours on both sides, not line or character counts.
    size_t horizontal_centers = 0, vertical_centers = 0;
};

// Reuse the selector's DPI-filtered component boxes from one cleaned crop.
[[nodiscard]] AxisEvidence estimate_text_axis(const std::vector<cv::Rect>& components);

struct TurnOrder {
    std::array<image::QuarterTurn, 4> turns;
    size_t initial_count; // If inconclusive, continue from here through the rest of turns.
};

[[nodiscard]] TurnOrder axis_candidates(TextAxis axis) noexcept;
} // namespace parsing::text_layer_pdf
