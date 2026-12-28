#include "pipeline/page_processing.h"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <tuple>

namespace parsing::process_pdf {
WordQuality WordEvidence::quality() const noexcept {
    if (invalid_boxes || invalid_utf8 || replacement || outside_page || duplicates || overlaps)
        return WordQuality::suspicious;
    return usable ? WordQuality::potentially_usable : WordQuality::absent;
}

namespace detail {
namespace {
using tables_to_json::Word;

// Decode a scalar without relying on the process locale. Reject truncated and
// overlong sequences, lone continuation bytes, surrogates and out-of-range values.
bool next_scalar(std::string_view& text, char32_t& value) {
    const auto lead = static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (lead < 0x80) {
        value = lead;
        return true;
    }
    if (lead < 0xc2 || lead > 0xf4) return false;
    const size_t extra = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
    if (text.size() < extra) return false;
    value = lead & (0x3f >> extra);
    for (size_t i = 0; i < extra; ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if ((byte & 0xc0) != 0x80) return false;
        value = (value << 6) | (byte & 0x3f);
    }
    text.remove_prefix(extra);
    constexpr char32_t minimum[] = {0, 0x80, 0x800, 0x10000};
    return value >= minimum[extra] && value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff);
}

bool whitespace(char32_t c) {
    return (c >= 9 && c <= 13) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
           c == 0x205f || c == 0x3000;
}

cv::Rect2d bounds(const Word& word) {
    return {word.left, word.top, word.right - word.left, word.bottom - word.top};
}

// Only the first reason counts. Never edit, reorder or remove source words.
bool plausible(const Word& word, cv::Size2d extent, WordEvidence& evidence) {
    if (!tables_to_json::keep_page_word(word, &evidence)) return false;
    std::string_view text(word.text);
    bool blank = true, replacement = false;
    while (!text.empty()) {
        char32_t c;
        if (!next_scalar(text, c)) {
            ++evidence.invalid_utf8;
            return false;
        }
        if (!whitespace(c)) blank = false;
        if (c == 0xfffd) replacement = true;
    }
    if (blank) {
        ++evidence.blank;
        return false;
    }
    if (replacement) {
        ++evidence.replacement;
        return false;
    }
    const auto box = bounds(word);
    if (!std::isfinite(box.area()) || box.area() <= 0) {
        ++evidence.invalid_boxes;
        return false;
    }
    // Tolerate clipping at the edge, but not a box mostly beyond the page.
    const cv::Rect2d page({}, extent);
    if ((page & box).area() < 0.5 * box.area()) {
        ++evidence.outside_page;
        return false;
    }
    return true;
}

WordEvidence summarize(std::vector<const Word*>& candidates, WordEvidence evidence) {
    const auto key = [](const Word* w) {
        return std::tie(w->top, w->left, w->bottom, w->right, w->text);
    };
    std::sort(candidates.begin(), candidates.end(),
              [&](const Word* a, const Word* b) { return key(a) < key(b); });
    // Exact copies are adjacent. Bound the less certain overlap check even on
    // a page with thousands of boxes on top of each other.
    constexpr size_t neighbors = 64;
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (i && key(candidates[i - 1]) == key(candidates[i])) {
            ++evidence.duplicates;
            continue;
        }
        const auto box = bounds(*candidates[i]);
        const auto end = candidates.begin() + i;
        const auto overlaps = [&](const Word* other) {
            const auto prior = bounds(*other);
            return (box & prior).area() > 0.5 * std::min(box.area(), prior.area());
        };
        if (std::any_of(end - std::min(i, neighbors), end, overlaps))
            ++evidence.overlaps;
        else
            ++evidence.usable;
    }
    return evidence;
}
} // namespace

WordEvidence assess_words(const std::vector<Word>& words, cv::Size2d extent,
                          tables_to_json::WordFilterCounts dropped) {
    WordEvidence evidence{dropped};
    std::vector<const Word*> candidates;
    for (const auto& word : words)
        if (plausible(word, extent, evidence)) candidates.push_back(&word);
    return summarize(candidates, evidence);
}

WordEvidence assess_assigned_words(const tables_to_json::Grid& grid, cv::Size2d extent) {
    WordEvidence evidence;
    std::vector<const Word*> candidates;
    for (const auto& group : grid)
        for (const auto& cell : group)
            for (const auto& word : cell.words)
                if (plausible(word, extent, evidence)) candidates.push_back(&word);
    return summarize(candidates, evidence);
}
} // namespace detail
} // namespace parsing::process_pdf
