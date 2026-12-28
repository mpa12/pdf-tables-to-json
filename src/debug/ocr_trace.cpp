#include "debug/ocr_trace.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <cmath>

namespace parsing::debug {
Attempt::Attempt(const text_layer_pdf::Candidate& candidate, cv::Point origin, RetryReason why)
    : mode(candidate.mode), preparation(candidate.preparation), crop(candidate.source + origin),
      text(candidate.text), score(candidate.score), coverage(candidate.coverage),
      doubtful(candidate.doubtful), below_confidence(candidate.below_confidence), reason(why) {
    // read_region already undid zoom and padding. Only the cell offset remains.
    for (const auto& word : candidate.words) {
        words.push_back({word.box + origin, word.text, word.confidence});
        for (const auto& symbol : word.symbols) words.back().symbols.push_back(symbol + origin);
    }
}

std::optional<double> Attempt::confidence() const {
    double sum = 0;
    size_t count = 0;
    for (const auto& word : words) {
        if (!std::isfinite(word.confidence) || word.confidence < 0) continue;
        sum += word.confidence;
        ++count;
    }
    if (!count) return std::nullopt;
    return sum / count;
}

std::string Attempt::display_text() const {
    if (upright_text) return *upright_text;
    // Candidate::text joins words with spaces for selection. Use the exporter's
    // line grouping on the unfiltered word boxes for the visual reconstruction.
    std::vector<tables_to_json::Word> line_words;
    for (const auto& word : words) {
        const cv::Rect2d box = word.box;
        line_words.push_back({box.x, box.y, box.br().x, box.br().y, word.text});
    }
    return tables_to_json::cell_text(std::move(line_words));
}
} // namespace parsing::debug
