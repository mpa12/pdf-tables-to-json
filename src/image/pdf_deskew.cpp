#include "pdf/pdf_deskew.h"
namespace parsing::rotate_pdf {
namespace {
// Deskew votes describe physical source strokes, not the geometry detector's
// scanline rectangles. Geometry consumers deliberately keep their old contract.
struct RuleVote {
    bool horizontal;
    double slope, intercept, lo, hi;
    size_t count;
    double x, y, xx, xy;

    void fit() {
        slope = (xy - x * y / count) / (xx - x * x / count);
        intercept = (y - slope * x) / count;
    }
    void add(double along, double across) {
        ++count;
        x += along;
        y += across;
        xx += along * along;
        xy += along * across;
    }
};

std::vector<RuleVote> alignment_votes(const cv::Mat& image) {
    const auto geometry = line_detection::detect(image, {minimum_fraction, true});
    cv::Mat gray, ink;
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    cv::threshold(gray, ink, 200, 255, cv::THRESH_BINARY_INV);
    std::vector<RuleVote> rules;
    for (const auto& segment : geometry.segments) {
        const auto& e = segment.endpoints;
        const bool horizontal = segment.horizontal;
        double lo = horizontal ? e[0] : e[1], hi = horizontal ? e[2] : e[3];
        double first = horizontal ? e[1] : e[0], last = horizontal ? e[3] : e[2];
        if (lo > hi) {
            std::swap(lo, hi);
            std::swap(first, last);
        }
        if (hi - lo < 1) continue;
        const int along_size = horizontal ? ink.cols : ink.rows;
        const int across_size = horizontal ? ink.rows : ink.cols;
        struct Sample {
            double along, across;
            int width;
        };
        std::vector<Sample> samples;
        std::vector<int> widths;
        // Fixed work per seed. Stay within its span; only search three pixels
        // for missing ink and never follow a run beyond 64 pixels per side.
        // Thus a table intersection cannot walk arbitrarily far into text.
        for (int i = 1; i < 80; ++i) {
            const int along = cvRound(lo + (hi - lo) * i / 80.0);
            const int across = cvRound(first + (last - first) * i / 80.0);
            const auto dark = [&](int p) {
                return along >= 0 && along < along_size && p >= 0 && p < across_size &&
                       (horizontal ? ink.at<uchar>(p, along) : ink.at<uchar>(along, p));
            };
            int seed = across;
            if (!dark(seed)) {
                bool found = false;
                for (int d = 1; d <= 3 && !found; ++d) {
                    for (int sign : {-1, 1}) {
                        if (dark(across + sign * d)) {
                            seed = across + sign * d;
                            found = true;
                            break;
                        }
                    }
                }
                if (!found) continue;
            }
            int low = seed, high = seed;
            while (seed - low < 64 && dark(low - 1)) --low;
            while (high - seed < 64 && dark(high + 1)) ++high;
            if (seed - low == 64 || high - seed == 64) continue;
            samples.push_back({double(along), (low + high) / 2.0, high - low + 1});
            widths.push_back(high - low + 1);
        }
        if (samples.size() < 40) continue;
        std::sort(widths.begin(), widths.end());
        const double width = widths[widths.size() / 2];
        RuleVote vote{horizontal, 0, 0, lo, hi, 0, 0, 0, 0, 0};
        // Discard width outliers (crossings, attached text) before regression.
        const auto usable = [&](const Sample& s) {
            return s.width >= width * 0.5 && s.width <= width * 1.5 + 1;
        };
        for (const auto& sample : samples)
            if (usable(sample)) vote.add(sample.along, sample.across);
        if (vote.count < 40 || vote.xx - vote.x * vote.x / vote.count <= 0) continue;
        vote.fit();
        double residual = 0;
        for (const auto& sample : samples) {
            if (!usable(sample)) continue;
            const double error = sample.across - vote.slope * sample.along - vote.intercept;
            residual += error * error;
        }
        // Straight source support, not just a long connected ink component.
        if (std::sqrt(residual / vote.count) > 1.0) continue;
        bool merged = false;
        for (auto& rule : rules) {
            if (rule.horizontal != horizontal ||
                std::abs(std::atan(rule.slope) - std::atan(vote.slope)) * 180 / CV_PI > 0.3)
                continue;
            const double start = std::max(rule.lo, lo), end = std::min(rule.hi, hi);
            if (end - start < 0.2 * std::min(rule.hi - rule.lo, hi - lo)) continue;
            // Tight center agreement at BOTH ends of the overlap preserves
            // nearby parallel rules and rejects mere crossings.
            const auto distance = [&](double p) {
                return std::abs((rule.slope - vote.slope) * p + rule.intercept - vote.intercept);
            };
            if (std::max(distance(start), distance(end)) > 1.5) continue;
            rule.count += vote.count;
            rule.x += vote.x;
            rule.y += vote.y;
            rule.xx += vote.xx;
            rule.xy += vote.xy;
            rule.fit();
            rule.lo = std::min(rule.lo, lo);
            rule.hi = std::max(rule.hi, hi);
            merged = true;
            break;
        }
        if (!merged) rules.push_back(vote);
    }
    return rules;
}
} // namespace

std::optional<Alignment> find_alignment(const cv::Mat& image) {
    double horizontal_sum = 0, vertical_sum = 0;
    size_t horizontal_count = 0, vertical_count = 0;
    for (const auto& rule : alignment_votes(image)) {
        const double angle = std::atan(rule.slope) * 180 / CV_PI;
        if (rule.horizontal) {
            horizontal_sum += angle;
            ++horizontal_count;
        } else {
            vertical_sum -= angle;
            ++vertical_count;
        }
    }
    if (!horizontal_count && !vertical_count) return std::nullopt;
    // Equal weight per recovered physical rule (including true zero slopes),
    // rather than per scanline/LSD fragment. Keep the larger-group mean and
    // the horizontal tie-break; neither length weighting nor a modal angle.
    if (horizontal_count >= vertical_count) return Alignment{horizontal_sum / horizontal_count};
    return Alignment{vertical_sum / vertical_count};
}

cv::Mat rotate_image(const cv::Mat& image, double angle) {
    const double radians = angle * CV_PI / 180.0;
    const double sine = std::abs(std::sin(radians));
    const double cosine = std::abs(std::cos(radians));
    const int width = static_cast<int>(std::ceil(image.cols * cosine + image.rows * sine));
    const int height = static_cast<int>(std::ceil(image.rows * cosine + image.cols * sine));
    cv::Mat matrix = cv::getRotationMatrix2D(
        cv::Point2f((image.cols - 1) / 2.0f, (image.rows - 1) / 2.0f), angle, 1.0);
    matrix.at<double>(0, 2) += (width - image.cols) / 2.0;
    matrix.at<double>(1, 2) += (height - image.rows) / 2.0;
    cv::Mat rotated;
    cv::warpAffine(image, rotated, matrix, cv::Size(width, height), cv::INTER_CUBIC,
                   cv::BORDER_CONSTANT, cv::Scalar(255, 255, 255));
    return rotated;
}

} // namespace parsing::rotate_pdf
