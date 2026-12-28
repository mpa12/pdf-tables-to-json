#include "ocr/artifact_retry.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <string_view>

namespace parsing::text_layer_pdf {
std::vector<cv::Rect> artifact_evidence(const CellLayout& layout, const cv::Mat& gray,
                                        const cv::Mat& corrected, int dpi) {
    if (gray.empty() || corrected.empty() || layout.content.empty()) return {};
    // A shadow may itself survive thresholding. Require surviving strokes,
    // not just an intersection with the union of word or line rectangles.
    const int unit = std::max(1, cvRound(dpi / 150.));
    const cv::Mat changed = gray != corrected;
    if (!cv::countNonZero(changed(layout.bounds))) return {};
    cv::Mat near;
    cv::dilate(changed, near,
               cv::getStructuringElement(cv::MORPH_RECT, {2 * unit + 1, 2 * unit + 1}));
    constexpr int ink_threshold = 225; // Same upper limit as pale recovery and layout.
    const cv::Mat strokes = layout.ink & (corrected < ink_threshold);
    cv::Mat labels, stats, centers;
    const int count = cv::connectedComponentsWithStats(strokes, labels, stats, centers);
    std::vector<cv::Rect> evidence;
    const int inset = 2 * unit;
    for (int i = 1; i < count; ++i) {
        const auto* s = stats.ptr<int>(i);
        const cv::Rect box(s[0], s[1], s[2], s[3]);
        if ((box & layout.bounds) != box || box.x < inset || box.y < inset ||
            box.br().x > gray.cols - inset || box.br().y > gray.rows - inset ||
            box.height < 4 * unit || box.height >= gray.rows * 0.85 ||
            box.width < 0.2 * box.height || box.width > 4 * box.height ||
            s[cv::CC_STAT_AREA] < 6 * unit * unit)
            continue;
        const cv::Mat crossing = near(box) & (labels(box) == i);
        if (cv::countNonZero(crossing) >= unit * unit)
            evidence.push_back(cv::boundingRect(crossing) + box.tl());
    }
    return evidence;
}

namespace {
using View = std::string_view;
View take_glyph(View& text) {
    size_t n = 1;
    while (n < text.size() && (text[n] & 0xc0) == 0x80) ++n;
    const auto glyph = text.substr(0, n);
    text.remove_prefix(n);
    return glyph;
}

// Only letters and numbers in the OCR languages may change. In particular,
// preserve every sign, decimal point, separator and unit symbol literally.
bool alphanumeric(View glyph) {
    if (glyph.size() == 1) {
        const char c = glyph.front();
        return ('0' <= c && c <= '9') || ('A' <= c && c <= 'Z') || ('a' <= c && c <= 'z');
    }
    return glyph.size() == 2 && ((glyph >= "А" && glyph <= "я") || glyph == "Ё" || glyph == "ё");
}

bool single_edit(View old, const Reading& reading, const std::vector<cv::Rect>& evidence) {
    View next = reading.text;
    size_t index = 0;
    bool edited = false;
    while (!old.empty() && !next.empty() && index < reading.symbols.size()) {
        const auto& symbol = reading.symbols[index++];
        const auto a = take_glyph(old);
        const auto b = take_glyph(next);
        if (a == b) continue;
        if (edited || !alphanumeric(a) || !alphanumeric(b)) return false;
        // Word boxes can be wide or miss the damaged glyph entirely. Require
        // the changed symbol of each alternative to touch the affected ink.
        if (std::none_of(evidence.begin(), evidence.end(),
                         [&](const auto& ink) { return !(ink & symbol).empty(); }))
            return false;
        edited = true;
    }
    return edited && old.empty() && next.empty() && index == reading.symbols.size();
}

bool corresponding(const cv::Rect& a, const cv::Rect& b) {
    const auto overlap = a & b;
    return !overlap.empty() && overlap.height * 2 >= std::max(a.height, b.height) &&
           overlap.width * 2 >= std::min(a.width, b.width);
}

bool supported(const Candidate& first, const Candidate& next,
               const std::vector<cv::Rect>& evidence) {
    if (next.words.size() != first.words.size()) return false;
    bool changed = false;
    for (size_t i = 0; i < next.words.size(); ++i) {
        const auto& before = first.words[i];
        const auto& after = next.words[i];
        if (!corresponding(before.box, after.box)) return false;
        if (before.text == after.text) continue;
        constexpr double min_word_confidence = 80;
        if (changed || after.confidence < min_word_confidence ||
            !single_edit(before.text, after, evidence))
            return false;
        changed = true;
    }
    return changed;
}
} // namespace

ArtifactChoice select_artifact(const std::vector<Candidate>& candidates,
                               const std::vector<cv::Rect>& evidence, bool independent) {
    if (candidates.size() != max_attempts || !independent) return {0, "duplicateInput"};
    const auto& first = candidates.front();
    const auto& gray = candidates[1];
    const auto& corrected = candidates[2];
    if (gray.text != corrected.text) return {0, "disagreement"};
    constexpr double min_score = 85, min_coverage = 0.85, max_loss = 0.03;
    for (const auto* retry : {&gray, &corrected}) {
        if (retry->below_confidence || retry->doubtful || retry->text.empty() ||
            retry->score < min_score || retry->coverage < min_coverage ||
            retry->coverage + max_loss < first.coverage)
            return {0, "weakReading"};
    }
    const size_t best = corrected.score > gray.score ? 2 : 1;
    if (first.text == gray.text) return {first.below_confidence ? best : 0, "confirmed"};
    if (!supported(first, gray, evidence) || !supported(first, corrected, evidence))
        return {0, "unsupportedEdit"};
    return {best, "localAgreement"};
}
} // namespace parsing::text_layer_pdf
