#include "ocr/cell_quality.h"
#include <algorithm>

namespace parsing::text_layer_pdf {
void evaluate(Candidate& result, const CellLayout& layout, int dpi) {
    const auto area = layout.content.empty() ? layout.text : layout.content;
    const int pixels = cv::countNonZero(layout.ink(area));
    const int unit = std::max(1, cvRound(dpi / 150.0));
    const bool visible = !layout.content.empty();
    if (result.words.empty()) {
        result.doubtful = visible;
        return;
    }
    cv::Mat remaining = layout.ink(area).clone();
    double sum = 0, weakest = 100;
    bool suspicious = false;
    for (const auto& word : result.words) {
        if (!result.text.empty()) result.text += ' ';
        result.text += word.text;
        // Count UTF-8 code points, not bytes or inserted word separators.
        const auto length = std::count_if(word.text.begin(), word.text.end(),
                                          [](unsigned char c) { return (c & 0xc0) != 0x80; });
        sum += length * word.confidence;
        weakest = std::min<double>(weakest, word.confidence);
        result.characters += length;
        const auto box = word.box & area;
        if (box.empty() || !cv::countNonZero(layout.ink(box)))
            suspicious = true;
        else
            remaining(box - area.tl()).setTo(0);
        if (word.text.find('|') != std::string::npos ||
            word.text.find("..,") != std::string::npos ||
            word.text.find(",,") != std::string::npos || word.text.find("�") != std::string::npos)
            suspicious = true;
    }
    result.coverage = 1.0 - double(cv::countNonZero(remaining)) / std::max(1, pixels);
    const double mean = sum / std::max<size_t>(1, result.characters);
    const bool sparse = !layout.multiline && area.height > 3 * unit &&
                        area.width > 1.8 * area.height * result.characters;
    result.score = 0.6 * mean + 0.15 * weakest + 25 * result.coverage - (suspicious ? 18 : 0) -
                   (sparse ? 15 : 0);
    result.doubtful = visible && (result.below_confidence || mean < 65 || weakest < 40 ||
                                  result.coverage < 0.85 || suspicious || sparse ||
                                  (layout.border && result.preparation == Preparation::Cleaned));
}

size_t select_candidate(const std::vector<Candidate>& candidates) {
    const auto& first = candidates.front();
    size_t best = 0;
    double threshold = first.score + 8;
    for (size_t i = 1; i < candidates.size(); ++i) {
        const auto& next = candidates[i];
        if (next.below_confidence || next.characters < first.characters || next.coverage < 0.8 ||
            next.coverage + 0.03 < first.coverage || next.score < 70)
            continue;
        if (next.text == first.text) {
            if (first.below_confidence && !next.doubtful) return i;
            continue;
        }
        // A conflicting reading needs independent support, not just higher confidence.
        const bool agreed = std::count_if(candidates.begin(), candidates.end(), [&](const auto& c) {
                                return !c.below_confidence && c.text == next.text;
                            }) >= 2;
        if (!agreed && (first.text.empty() || next.coverage < first.coverage + 0.15)) continue;
        if (next.doubtful || next.characters < 2) continue;
        const double score = next.score + (agreed ? 4 : 0);
        if (score > threshold) {
            best = i;
            threshold = score;
        }
    }
    return best;
}
} // namespace parsing::text_layer_pdf
