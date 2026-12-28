#include "debug/ocr_labels.h"
#include <algorithm>
#include <cmath>

namespace parsing::debug {
namespace {
constexpr Color gray{122, 128, 138}, yellow{236, 194, 14}, dark_green{0, 102, 42};

OcrLabel source(const CellTrace& cell) {
    if (cell.outcome == Outcome::native) return {dark_green, "PDF"};
    if (cell.outcome == Outcome::no_mapped_words) return {gray, "no mapped PDF words"};
    if (cell.outcome == Outcome::outside) return {gray, "outside"};
    if (cell.outcome == Outcome::confirmed_empty) return {gray, "confirmed empty"};
    if (cell.outcome == Outcome::recovery_failed) return {gray, "no recovery"};
    if (cell.outcome == Outcome::empty_layout) return {gray, "empty layout"};
    if (cell.recovered) return {orange, "pale recovery"};
    return {blue, cell.pale ? "OCR (pale)" : "OCR"};
}

} // namespace

std::string mode_name(tesseract::PageSegMode mode) {
    switch (mode) {
    case tesseract::PSM_SINGLE_BLOCK:
        return "block";
    case tesseract::PSM_SINGLE_LINE:
        return "line";
    case tesseract::PSM_SINGLE_WORD:
        return "word";
    case tesseract::PSM_SINGLE_CHAR:
        return "char";
    default:
        return "PSM " + std::to_string(mode);
    }
}

namespace {
OcrLabel confidence(const Attempt& first) {
    const auto mean = first.confidence();
    if (!mean) return {purple, "? unknown"};
    const auto color = *mean >= 90 ? dark_green : *mean >= 75 ? yellow : *mean >= 50 ? orange : red;
    // Truncate rather than round through a color boundary.
    return {color, std::to_string(static_cast<int>(std::floor(*mean)))};
}

OcrLabel retries(const CellTrace& cell) {
    const auto& attempts = cell.attempts;
    const auto& first = attempts.front();
    const auto& winner = attempts.at(*cell.chosen);
    OcrLabel label{gray, "no retry"};
    if (attempts.size() > 1) {
        const bool confirmed =
            std::any_of(attempts.begin() + 1, attempts.end(), [&](const auto& a) {
                return !a.below_confidence && !a.text.empty() && a.text == first.text;
            });
        if (cell.outcome == Outcome::accepted && winner.text != first.text)
            label = {dark_green, "changed"};
        else if (confirmed)
            label = {yellow, "confirmed"};
        else
            label = {orange, "alternatives rejected"};
        for (size_t i = 0; i < attempts.size(); ++i) {
            if (i) label.value += '\n';
            label.value += (*cell.chosen == i ? "*" : "") + std::to_string(i + 1) + ": ";
            label.value += attempts[i].words.empty() ? "[empty]" : attempts[i].display_text();
        }
    }
    if (cell.outcome != Outcome::accepted || winner.doubtful) {
        label.alert = true;
        label.status += cell.outcome == Outcome::rejected ? " / rejected" : " / unresolved";
    }
    return label;
}
} // namespace

OcrLabel ocr_label(OcrView view, const CellTrace& cell) {
    if (view == OcrView::source) {
        auto label = source(cell);
        if (cell.native_rejected) {
            label.alert = true;
            label.status += " / PDF rejected";
        }
        return label;
    }
    if (cell.attempts.empty()) {
        if (view == OcrView::retries) return {gray, "no retry"};
        if (view == OcrView::regions) return {gray, "skip: " + source(cell).status};
        if (cell.outcome == Outcome::native)
            return {blue, "PDF", view == OcrView::first ? cell.native_text : ""};
        return source(cell);
    }
    const auto& first = cell.attempts.front();
    if (view == OcrView::regions) return {blue, mode_name(first.mode)};
    if (view == OcrView::confidence) return confidence(first);
    if (view == OcrView::retries) return retries(cell);
    const bool empty = first.words.empty();
    std::string status = empty ? "empty" : "OCR";
    if (first.below_confidence) status += " / rejected";
    return {gray, status, first.display_text(), empty || first.below_confidence};
}
} // namespace parsing::debug
