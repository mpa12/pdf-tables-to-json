#include "ocr/cell_layout.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>

namespace parsing::text_layer_pdf {
namespace {
// Count internal whitespace runs, not margins or gaps within a glyph.
int gaps(const cv::Mat& projection, int minimum) {
    int blank = 0, count = 0;
    for (size_t i = 0; i < projection.total(); ++i) {
        if (!projection.data[i]) {
            ++blank;
        } else {
            if (blank >= minimum) ++count;
            blank = 0;
        }
    }
    return count;
}
} // namespace

std::optional<CellLayout> analyze_cell(const cv::Mat& cell, int image_dpi) {
    if (cell.empty()) return std::nullopt;
    cv::Mat gray = cell;
    if (cell.channels() == 3) cv::cvtColor(cell, gray, cv::COLOR_RGB2GRAY);
    cv::Mat ink = gray < 225;
    // Clear continuous perimeter runs before labeling: a corner can join
    // two residual rules into a single component spanning both axes.
    bool border = false;
    for (auto line : {ink.row(0), ink.row(ink.rows - 1), ink.col(0), ink.col(ink.cols - 1)})
        if (line.total() > 4 && cv::countNonZero(line) >= 0.9 * line.total()) {
            line.setTo(0);
            border = true;
        }
    cv::Mat labels, stats, centers;
    const int count = cv::connectedComponentsWithStats(ink, labels, stats, centers);
    const int edge = std::max(1, cvRound(image_dpi / 150.0));
    cv::Rect text, content;
    int glyphs = 0;
    std::vector<int> heights;
    for (int i = 1; i < count; ++i) {
        const int* s = stats.ptr<int>(i);
        const cv::Rect box(s[0], s[1], s[2], s[3]);
        const bool at_x = box.x < edge || box.br().x > cell.cols - edge;
        const bool at_y = box.y < edge || box.br().y > cell.rows - edge;
        // A short horizontal stroke can be the entire value. Reject only
        // thin, extended edge traces and isolated specks on the perimeter.
        if ((at_x && box.width <= edge && box.height >= 0.6 * cell.rows) ||
            (at_y && box.height <= edge && box.width >= 0.6 * cell.cols) ||
            ((at_x || at_y) && s[cv::CC_STAT_AREA] <= edge)) {
            if (s[cv::CC_STAT_AREA] > edge) border = true;
            ink(box).setTo(0, labels(box) == i);
            continue;
        }
        // Short fragments along the frame are weak evidence for retrying a blank.
        // Keep them in the primary layout, but require a plausible interior glyph.
        const int inset = 2 * edge;
        if (box.x >= inset && box.y >= inset && box.br().x <= cell.cols - inset &&
            box.br().y <= cell.rows - inset && box.height >= 4 * edge && box.width >= 2 * edge &&
            box.width >= 0.22 * box.height && box.width <= 4 * box.height &&
            box.height < 0.85 * cell.rows && s[cv::CC_STAT_AREA] >= 6 * edge * edge &&
            s[cv::CC_STAT_AREA] >= 0.12 * box.area()) {
            content |= box;
            ++glyphs;
        }
        text |= box;
        heights.push_back(box.height);
    }
    if (text.empty()) return std::nullopt;

    // Use the upper median so a detached dot does not set the scale of an 'i'.
    auto middle = heights.begin() + heights.size() / 2;
    std::nth_element(heights.begin(), middle, heights.end());
    const int height = *middle;
    cv::Mat rows, columns;
    cv::reduce(ink(text), rows, 1, cv::REDUCE_MAX);
    cv::reduce(ink(text), columns, 0, cv::REDUCE_MAX);
    const int lines = 1 + gaps(rows, std::max(2, cvRound(0.45 * height)));
    // Horizontal PSM alternatives cannot recover a vertical run. A lone mark
    // near the frame is often a corner, not an isolated character.
    if ((glyphs > 1 && content.height > 1.6 * content.width) ||
        (glyphs == 1 &&
         (content.y < 4 * edge || content.br().y > cell.rows - 4 * edge || content.x < 4 * edge ||
          content.br().x > cell.cols - 4 * edge || content.height < 6 * edge)))
        content = {};
    CellLayout block{{0, 0, cell.cols, cell.rows},
                     tesseract::PSM_SINGLE_BLOCK,
                     ink,
                     text,
                     height,
                     border,
                     lines > 1,
                     content};
    const double aspect = double(text.width) / text.height;
    const bool dash =
        heights.size() == 1 && aspect >= 2.5 && text.height <= 3 * edge && text.width >= 3 * edge;
    if (!dash && (lines != 1 || text.height > 1.5 * height || height < 5 * edge)) return block;

    // Vertical projection joins stacked parts. A wide connected blob may
    // contain touching letters; it is not evidence for a single character.
    const int groups = 1 + gaps(columns, 1);
    tesseract::PageSegMode mode;
    // Tiny upright fragments can also be rotated punctuation or scan debris.
    // Leave them to normal segmentation rather than forcing a character.
    const int shortest = *std::min_element(heights.begin(), heights.end());
    if (!dash && ((aspect < 0.3 && heights.size() == 1) || (groups == 1 && height < 7 * edge) ||
                  (shortest < 0.2 * height && text.height > 1.1 * height)))
        return block;
    if (dash || (groups == 1 && aspect <= 1.2 && heights.size() <= 3))
        mode = tesseract::PSM_SINGLE_CHAR;
    else if (groups < 2 || aspect < 0.8)
        return block;
    // Uniform runs can be codes or several tightly spaced tokens. Word
    // segmentation can introduce punctuation or merge such values.
    else if (gaps(columns, std::max(2, cvRound(0.32 * height))) || shortest >= 0.8 * height)
        mode = tesseract::PSM_SINGLE_LINE;
    else
        mode = tesseract::PSM_SINGLE_WORD;

    // Keep existing white space without crossing the cell boundary.
    const int pad = dash ? 5 * edge : std::max(edge, cvRound(height * 0.4));
    const cv::Rect padded(text.x - pad, text.y - pad, text.width + 2 * pad, text.height + 2 * pad);
    block.bounds &= padded;
    block.mode = mode;
    return block;
}
} // namespace parsing::text_layer_pdf
