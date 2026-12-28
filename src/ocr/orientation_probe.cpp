#include "ocr/orientation_probe.h"
#include <opencv2/imgproc.hpp>
#include <tesseract/unichar.h>
#include <algorithm>
#include <locale>
#include <stdexcept>
#include <string>
#include <utility>

namespace parsing::text_layer_pdf {
namespace {
using Turn = image::QuarterTurn;

// Calibrate on labelled crops, tracking wrong votes separately from abstentions.
// A score is relative support, not a probability. See docs/12_quality.md.
constexpr int min_contrast = 14; // Same minimum as sample selection.
constexpr int layout_threshold = 225;
constexpr size_t min_useful = 2, full_support = 4;
constexpr double min_score = 72, min_margin = 9;
constexpr double pair_score = 82, pair_margin = 14;

struct Evidence {
    Turn turn;
    std::string text;
    double score;
    bool sufficient;
};

Evidence evidence(Turn turn, Candidate reading) {
    // Use the UTF-8 locale explicitly, without changing global character classification.
    static const std::locale unicode("C.UTF-8");
    const auto scalars = tesseract::UNICHAR::UTF8ToUTF32(reading.text.c_str());
    const size_t useful = std::count_if(scalars.begin(), scalars.end(), [](auto c) {
        return std::isalnum(static_cast<wchar_t>(c), unicode);
    });
    // evaluate() already weights confidence by code points and penalizes sparse or
    // suspicious fragments. Discount short readings and boxes that omit visible ink.
    const double support = 0.5 + 0.5 * std::min(useful, full_support) / full_support;
    const double score = useful ? std::max(0.0, reading.score) * support * reading.coverage : 0;
    return {turn, std::move(reading.text), score,
            !reading.doubtful && useful >= min_useful && 2 * useful >= reading.characters};
}

ProbeReason decide(const std::vector<Evidence>& readings, bool pair) {
    if (std::none_of(readings.begin(), readings.end(),
                     [](const auto& r) { return !r.text.empty(); }))
        return ProbeReason::Empty;
    const auto& best = readings.front();
    if (readings.size() < 2 || !best.sufficient || best.score < (pair ? pair_score : min_score))
        return ProbeReason::Weak;
    for (size_t i = 1; i < readings.size(); ++i)
        if (readings[i].text == best.text) return ProbeReason::Symmetric;
    if (best.score - readings[1].score < (pair ? pair_margin : min_margin))
        return ProbeReason::Ambiguous;
    return ProbeReason::Decisive;
}
} // namespace

cv::Mat detail::prepare_probe(const cv::Mat& crop, int image_dpi) {
    if (image_dpi <= 0 || crop.type() != CV_8UC1)
        throw std::invalid_argument("Expected a grayscale cell and positive DPI");
    if (crop.empty()) return {};
    double dark, light;
    cv::minMaxLoc(crop, &dark, &light);
    if (light - dark < min_contrast) return {};
    // Never use a glyph-size filter for trimming. A single dot may change a number.
    const auto extent = cv::boundingRect(crop < light);
    const int pad = std::max(2, cvRound(image_dpi / 25.0));
    cv::Mat pixels;
    cv::copyMakeBorder(crop(extent), pixels, pad, pad, pad, pad,
                       cv::BORDER_CONSTANT | cv::BORDER_ISOLATED, 255);
    // Map a pale-only sample into the range seen by analyze_cell, once for all turns.
    if (dark >= layout_threshold) {
        const double scale = 255 / (light - dark);
        pixels.convertTo(pixels, CV_8U, scale, -dark * scale);
    }
    return pixels;
}

OrientationProbe detail::compare_turns(TextAxis axis, const ReadTurn& read) {
    OrientationProbe result;
    std::vector<Evidence> readings;
    const auto order = axis_candidates(axis);
    for (size_t i = 0; i < order.turns.size(); ++i) {
        const auto turn = order.turns[i];
        if (auto candidate = read(turn)) {
            ++result.calls;
            readings.push_back(evidence(turn, std::move(*candidate)));
            result.scores[static_cast<size_t>(turn) / 90] = readings.back().score;
        }
        if (i + 1 != order.initial_count && i + 1 != order.turns.size()) continue;
        std::sort(readings.begin(), readings.end(),
                  [](const auto& a, const auto& b) { return a.score > b.score; });
        const bool pair = i + 1 < order.turns.size();
        if (pair && result.calls < order.initial_count) continue;
        result.reason = decide(readings, pair);
        if (result.reason == ProbeReason::Decisive) {
            result.correction = readings.front().turn;
            break;
        }
    }
    return result;
}

OrientationProbe probe_orientation(const cv::Mat& gray_crop, TextAxis axis, WorkerOcr& worker,
                                   int image_dpi) {
    const auto sample = detail::prepare_probe(gray_crop, image_dpi);
    if (sample.empty()) return {};
    return detail::compare_turns(axis, [&](Turn turn) {
        return detail::read_probe(image::turn_image(sample, turn), worker, image_dpi);
    });
}
} // namespace parsing::text_layer_pdf
