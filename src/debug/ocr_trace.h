#pragma once
#include "ocr/cell_quality.h"
#include "pipeline/pdf_extract_tables.h"
#include <optional>
#include <string>
#include <vector>

namespace parsing::debug {
enum class RetryReason { none, doubtful, column, artifact };
enum class Outcome {
    outside,
    native,
    no_mapped_words,
    confirmed_empty,
    recovery_failed,
    empty_layout,
    no_words,
    rejected,
    clipped,
    accepted
};

// A snapshot before selection consumes the candidates. Unlike Candidate, all
// boxes here are in aligned page pixels, without retry padding or magnification.
struct Attempt {
    struct Word {
        cv::Rect box;
        std::string text;
        float confidence;
        std::vector<cv::Rect> symbols{};
    };
    tesseract::PageSegMode mode;
    text_layer_pdf::Preparation preparation;
    cv::Rect crop;
    std::string text;
    double score, coverage;
    bool doubtful, below_confidence;
    RetryReason reason;
    std::vector<Word> words;
    // Preserve reading order when the observer needs page-space word boxes.
    std::optional<std::string> upright_text;

    Attempt(const text_layer_pdf::Candidate& candidate, cv::Point origin, RetryReason why);
    [[nodiscard]] std::optional<double> confidence() const;
    [[nodiscard]] std::string display_text() const;
};

struct ArtifactTrace {
    std::vector<cv::Rect> evidence; // Aligned page pixels.
    std::string decision;
};

struct CellTrace {
    Outcome outcome = Outcome::outside;
    bool native_rejected = false;
    std::string native_rejection_reason;
    size_t mapped_words = 0;
    std::string native_text;
    std::optional<process_pdf::CellCoverage> coverage; // Not evaluated in native mode.
    bool recovered = false; // Successful recover_text, not the adaptive confidence gate.
    bool pale = false;
    std::vector<Attempt> attempts;
    std::optional<ArtifactTrace> artifact;
    std::optional<size_t> chosen; // Zero-based, even if the winner was rejected.
};
} // namespace parsing::debug
