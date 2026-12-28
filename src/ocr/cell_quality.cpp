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
    constexpr int min_sparse_height_units = 3;
    constexpr double max_character_aspect = 1.8;
    const bool sparse = !layout.multiline && area.height > min_sparse_height_units * unit &&
                        area.width > max_character_aspect * area.height * result.characters;
    result.score = 0.6 * mean + 0.15 * weakest + 25 * result.coverage - (suspicious ? 18 : 0) -
                   (sparse ? 15 : 0);
    constexpr int min_mean_confidence = 65;
    constexpr int min_word_confidence = 40;
    constexpr double min_ink_coverage = 0.85;
    result.doubtful = visible && (result.below_confidence || mean < min_mean_confidence ||
                                  weakest < min_word_confidence ||
                                  result.coverage < min_ink_coverage || suspicious || sparse ||
                                  (layout.border && result.preparation == Preparation::Cleaned));
}

size_t select_candidate(const std::vector<Candidate>& candidates) {
    constexpr int required_score_gain = 8;
    constexpr double min_retry_coverage = 0.8;
    constexpr double max_coverage_loss = 0.03;
    constexpr int min_retry_score = 70;
    constexpr double unconfirmed_coverage_gain = 0.15;
    constexpr int min_replacement_characters = 2;
    constexpr int agreement_bonus = 4;
    const auto& first = candidates.front();
    size_t best = 0;
    double threshold = first.score + required_score_gain;
    for (size_t i = 1; i < candidates.size(); ++i) {
        const auto& next = candidates[i];
        if (next.below_confidence || next.characters < first.characters ||
            next.coverage < min_retry_coverage ||
            next.coverage + max_coverage_loss < first.coverage || next.score < min_retry_score)
            continue;
        if (next.text == first.text) {
            if (first.below_confidence && !next.doubtful) return i;
            continue;
        }
        // A conflicting reading needs independent support, not just higher confidence.
        const bool agreed = std::count_if(candidates.begin(), candidates.end(), [&](const auto& c) {
                                return !c.below_confidence && c.text == next.text;
                            }) >= 2;
        if (!agreed &&
            (first.text.empty() || next.coverage < first.coverage + unconfirmed_coverage_gain))
            continue;
        if (next.doubtful || next.characters < min_replacement_characters) continue;
        const double score = next.score + (agreed ? agreement_bonus : 0);
        if (score > threshold) {
            best = i;
            threshold = score;
        }
    }
    return best;
}
} // namespace parsing::text_layer_pdf
