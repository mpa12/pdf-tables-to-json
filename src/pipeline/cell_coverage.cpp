#include "pipeline/page_processing.h"
#include "pipeline/grid_selection.h"
#include "pdf/coordinates.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <limits>

namespace parsing::process_pdf {
size_t TableCoverage::count(Coverage state) const {
    return std::count_if(cells.begin(), cells.end(),
                         [state](const auto& cell) { return cell.state == state; });
}

namespace detail {
namespace {
constexpr double pixels_per_point = pdf::pixels_per_point(pdf::default_dpi);

cv::Rect pixels(const tables_to_json::Word& word) {
    return {cvRound(word.left * pixels_per_point), cvRound(word.top * pixels_per_point),
            cvRound((word.right - word.left) * pixels_per_point),
            cvRound((word.bottom - word.top) * pixels_per_point)};
}

// Even a small amount of uncovered ink may be a minus before a long number.
bool has_detached_sign(const cv::Mat& uncovered, const cv::Rect& text) {
    constexpr double min_width_in_text_heights = 0.15;
    constexpr int min_aspect_ratio = 2;
    if (text.x <= 0) return false;
    const auto left = uncovered(cv::Rect(0, text.y, text.x, text.height));
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(left, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    for (const auto& contour : contours) {
        const auto mark = cv::boundingRect(contour);
        if (mark.width >= min_width_in_text_heights * text.height &&
            mark.width >= min_aspect_ratio * mark.height && mark.br().x < text.x &&
            text.x - mark.br().x < text.height)
            return true;
    }
    return false;
}

enum class Frame { uncorrected, upright };

CellCoverage check_coverage(const tables_to_json::GridCell& cell, const cv::Mat& gray,
                            const cv::Mat& binary, bool adaptive, Frame frame) {
    constexpr int ink_threshold = 225;
    constexpr double max_word_to_cell_ratio = 2.0;
    constexpr double min_inside_fraction = 0.9;
    constexpr double max_overlap_fraction = 0.5;
    constexpr double max_missing_ink_fraction = 0.05;
    const auto region = cell.interior & cv::Rect({}, gray.size());
    if (region.empty()) return {Coverage::uncertain, "outsidePage"};
    // A blank binary crop may still contain pale strokes. Do not recover
    // them here: recovery writes into the first-pass image.
    const auto blank_interior = [&] {
        double darkest, brightest;
        cv::minMaxLoc(gray(region), &darkest, &brightest);
        return darkest == brightest && darkest >= ink_threshold;
    };
    if (cell.words.empty()) {
        if (cv::countNonZero(binary(region) < ink_threshold))
            return {Coverage::missing_text, "inkWithoutWords"};
        if (blank_interior()) return {Coverage::confirmed_empty, "blankInterior"};
        return {Coverage::uncertain, "possiblePaleInk"};
    }

    cv::Mat ink = (adaptive ? binary : gray)(region) < ink_threshold;
    const int total = cv::countNonZero(ink);
    if (!total) return {blank_interior() ? Coverage::invalid_words : Coverage::uncertain, "noInk"};
    cv::Mat covered = cv::Mat::zeros(region.size(), CV_8U);
    cv::Rect text;
    for (const auto& word : cell.words) {
        if (word.text.find("\xef\xbf\xbd") != std::string::npos)
            return {Coverage::invalid_words, "replacementCharacter"};
        tables_to_json::WordFilterCounts dropped;
        if (!tables_to_json::keep_page_word(word, &dropped))
            return {Coverage::invalid_words, dropped.blank ? "blankWord" : "invalidBox"};
        const auto box = pixels(word);
        if (box.empty() || box.width > max_word_to_cell_ratio * region.width ||
            box.height > max_word_to_cell_ratio * region.height)
            return {Coverage::invalid_words, "invalidBox"};
        const auto local = (box & region) - region.tl();
        if (local.empty() || local.area() < min_inside_fraction * box.width * box.height)
            return {Coverage::invalid_words, "outsideCell"};
        if (!cv::countNonZero(ink(local))) return {Coverage::invalid_words, "wordWithoutInk"};
        if (cv::countNonZero(covered(local)) > max_overlap_fraction * local.area())
            return {Coverage::invalid_words, "overlappingWords"};
        text |= local;
        covered(local).setTo(255);
    }
    ink.setTo(0, covered);
    const int missing = cv::countNonZero(ink);
    if (missing > max_missing_ink_fraction * total) return {Coverage::incomplete, "uncoveredInk"};
    if (frame == Frame::upright && missing && has_detached_sign(ink, text))
        return {Coverage::incomplete, "detachedSign"};

    // Passing the original ink test does not rule out a malformed string or
    // a small word hidden under a larger one. Check only this cell's words.
    const auto words = assess_words(cell.words, cv::Size2d(gray.size()) / pixels_per_point);
    if (words.invalid_utf8) return {Coverage::invalid_words, "invalidUtf8", true};
    if (words.blank) return {Coverage::invalid_words, "blankWord", true};
    if (words.overlaps || words.duplicates)
        return {Coverage::invalid_words, "overlappingWords", true};
    if (words.outside_page) return {Coverage::invalid_words, "outsideCell", true};
    if (words.invalid_boxes) return {Coverage::invalid_words, "invalidBox", true};
    return {Coverage::reliable_native, "covered", true};
}

// If all supporters cross a common row or column, they could be a single
// rotated heading. Use physical interiors even when logical indexing failed.
struct Positions {
    int left = 0, top = 0;
    int right = std::numeric_limits<int>::max(), bottom = std::numeric_limits<int>::max();

    void include(cv::Rect box) {
        left = std::max(left, box.x);
        right = std::min(right, box.br().x);
        top = std::max(top, box.y);
        bottom = std::min(bottom, box.br().y);
    }

    bool distributed() const { return left >= right && top >= bottom; }
};
} // namespace

CellCoverage assess_cell(const tables_to_json::GridCell& cell, const cv::Mat& gray,
                         const cv::Mat& binary, bool adaptive) {
    return check_coverage(cell, gray, binary, adaptive, Frame::upright);
}

NativeOrientation native_orientation(const std::vector<tables_to_json::GridCell>& group,
                                     const cv::Mat& gray, const cv::Mat& binary, bool adaptive,
                                     std::vector<NativeSample>* samples) {
    constexpr double min_agreement = 0.75;
    NativeOrientation result;
    std::array<Positions, 4> positions{};
    bool has_direction = false, conflict = false;
    if (samples) samples->clear();
    for (size_t i = 0; i < group.size(); ++i) {
        const auto& cell = group[i];
        if (cell.words.empty()) continue;
        ++result.mapped_cells;
        if (samples) samples->push_back({i, std::nullopt});
        std::optional<image::QuarterTurn> direction;
        for (const auto& word : cell.words) {
            if (!word.native_correction) continue;
            has_direction = true;
            if (direction && direction != word.native_correction) {
                conflict = true;
                direction.reset();
                break;
            }
            direction = word.native_correction;
        }
        if (!direction) continue;
        const auto index = static_cast<size_t>(*direction) / 90;
        if (index >= result.votes.size() || static_cast<int>(*direction) % 90 != 0) continue;
        if (check_coverage(cell, gray, binary, adaptive, Frame::uncorrected).state !=
            Coverage::reliable_native)
            continue;
        if (samples) samples->back().correction = direction;
        ++result.reliable_cells;
        ++result.votes[index];
        positions[index].include(cell.interior);
    }
    const auto best = std::max_element(result.votes.begin(), result.votes.end());
    const auto winner = best - result.votes.begin();
    if (!result.mapped_cells)
        result.reason = "noNativeWords";
    else if (!has_direction)
        result.reason = "noDirection";
    else if (!result.reliable_cells)
        result.reason = conflict ? "conflictingDirections" : "invalidNativeCoverage";
    else if (*best < min_agreement * result.reliable_cells)
        result.reason = "conflictingDirections";
    else if (*best < min_native_support)
        result.reason = "insufficientSupport";
    else if (!positions[winner].distributed())
        result.reason = "concentratedSupport";
    else {
        result.correction = static_cast<image::QuarterTurn>(90 * winner);
        result.reason = "nativeConsensus";
    }
    return result;
}

std::vector<TableCoverage> assess_tables(const GridSelection& geometry, const cv::Mat& gray,
                                         const std::vector<tables_to_json::TableFrame>& frames) {
    std::vector<TableCoverage> tables;
    auto next = frames.begin();
    for (size_t group = 0; group < geometry.grid.size(); ++group) {
        if (geometry.grid[group].empty()) continue;
        const auto* frame = next != frames.end() && next->group == group ? &*next++ : nullptr;
        const auto& cells = frame ? frame->cells : geometry.grid[group];
        tables.push_back({group, {}});
        auto& decisions = tables.back().cells;
        decisions.reserve(cells.size());
        for (const auto& cell : cells)
            decisions.push_back(assess_cell(cell, frame ? frame->gray : gray,
                                            frame ? frame->binary : geometry.binary,
                                            geometry.adaptive));
    }
    return tables;
}
} // namespace detail
} // namespace parsing::process_pdf
