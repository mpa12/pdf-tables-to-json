#include "pdf/pdf_deskew.h"
namespace parsing::rotate_pdf {
namespace {
// Deskew votes describe physical source strokes, not the geometry detector's
// scanline rectangles. Geometry consumers deliberately keep their old contract.
struct RuleVote {
    bool horizontal;
    double slope, intercept, lo, hi;
    size_t count;
    double x, y, xx, xy, thickness;

    double angle() const { return (horizontal ? 1 : -1) * std::atan(slope) * 180 / CV_PI; }
    bool contains(double p) const {
        const double margin = std::max(3., 2 * thickness);
        return p >= lo - margin && p <= hi + margin;
    }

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
    cv::Mat gray = image, ink;
    if (image.type() != CV_8UC1) cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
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
        RuleVote vote{horizontal, 0, 0, lo, hi, 0, 0, 0, 0, 0, width};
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
struct Axis {
    bool horizontal;
    size_t count = 0;
    double sum = 0;
    double mean() const { return sum / count; }
};

Axis majority(const std::vector<RuleVote>& rules) {
    Axis horizontal{true}, vertical{false};
    for (const auto& rule : rules) {
        auto& axis = rule.horizontal ? horizontal : vertical;
        ++axis.count;
        axis.sum += rule.angle();
    }
    return horizontal.count >= vertical.count ? horizontal : vertical;
}
} // namespace

std::optional<Alignment> find_alignment(const cv::Mat& image) {
    const auto axis = majority(alignment_votes(image));
    if (!axis.count) return std::nullopt;
    return Alignment{axis.mean()};
}

std::optional<Alignment> find_table_alignment(const cv::Mat& image) {
    const auto rules = alignment_votes(image);
    if (rules.size() < 5 || rules.size() > 1024) return std::nullopt;
    // A dense scan may fragment one axis below the detector length limit.
    // Mixing directions on a sheared scan can disturb otherwise straight borders.
    const auto axis = majority(rules);
    constexpr double minimum_angle = 0.04;
    if (axis.count >= 5) {
        Axis consistent{axis.horizontal};
        size_t crossings = 0;
        for (const auto& rule : rules) {
            if (rule.horizontal != axis.horizontal || std::abs(rule.angle() - axis.mean()) > 0.4)
                continue;
            ++consistent.count;
            consistent.sum += rule.angle();
            // Look for short perpendicular ink at multiple positions even when
            // the opposite rules fall below the long-stroke length threshold.
            if (crossings >= 3) continue;
            const int offset = cvRound(std::max(5., 2 * rule.thickness));
            for (int p = cvRound(rule.lo); p <= cvRound(rule.hi); ++p) {
                const int q = cvRound(rule.slope * p + rule.intercept);
                const auto dark = [&](int d) {
                    const cv::Point point =
                        rule.horizontal ? cv::Point(p, q + d) : cv::Point(q + d, p);
                    return cv::Rect({}, image.size()).contains(point) &&
                           image.ptr<uchar>(point.y)[point.x * image.channels()] < 200;
                };
                if (dark(0) &&
                    ((dark(offset) && dark(2 * offset)) || (dark(-offset) && dark(-2 * offset)))) {
                    ++crossings;
                    break;
                }
            }
        }
        if (crossings >= 3 && consistent.count >= 5 && consistent.count >= 0.9 * axis.count) {
            if (std::abs(consistent.mean()) < minimum_angle) return std::nullopt;
            return Alignment{consistent.mean()};
        }
    }
    // Intersect finite strokes, not their infinite extensions. Both axes must
    // agree on the correction; a perspective fan is not a rotation.
    constexpr double tolerance = 0.25;
    std::vector<double> support(rules.size());
    for (size_t i = 0; i < rules.size(); ++i) {
        const auto& h = rules[i];
        if (!h.horizontal) continue;
        for (size_t j = 0; j < rules.size(); ++j) {
            const auto& v = rules[j];
            if (v.horizontal) continue;
            const double delta = std::abs(h.angle() - v.angle());
            if (delta >= tolerance) continue;
            const double x = (v.intercept + v.slope * h.intercept) / (1 - v.slope * h.slope);
            if (!h.contains(x) || !v.contains(h.slope * x + h.intercept)) continue;
            support[i] += 1 - delta / tolerance;
            support[j] += 1 - delta / tolerance;
        }
    }
    std::vector<std::pair<double, double>> votes;
    double total = 0;
    for (size_t i = 0; i < rules.size(); ++i) {
        if (support[i] <= 1) continue;
        const auto& rule = rules[i];
        const double weight = (rule.hi - rule.lo) * std::sqrt(support[i]);
        votes.emplace_back(rule.angle(), weight);
        total += weight;
    }
    if (votes.size() < 5) return std::nullopt;
    std::sort(votes.begin(), votes.end());
    double cumulative = 0, median = 0;
    for (const auto& [angle, weight] : votes) {
        cumulative += weight;
        if (cumulative >= total / 2) {
            median = angle;
            break;
        }
    }
    // Do not average unrelated local inclinations into a page-wide skew.
    int horizontal = 0, vertical = 0;
    double sum = 0, mass = 0;
    for (size_t i = 0; i < rules.size(); ++i) {
        const auto& rule = rules[i];
        if (support[i] <= 1 || std::abs(rule.angle() - median) > tolerance) continue;
        ++(rule.horizontal ? horizontal : vertical);
        const double weight = (rule.hi - rule.lo) * std::sqrt(support[i]);
        sum += weight * rule.angle();
        mass += weight;
    }
    if (std::min(horizontal, vertical) < 2 || horizontal + vertical < 5 || mass < 0.75 * total)
        return std::nullopt;
    const double angle = sum / mass;
    if (std::abs(angle) < minimum_angle) return std::nullopt;
    return Alignment{angle};
}

Rotation rotation(cv::Size source, double angle) {
    const double radians = angle * CV_PI / 180.0;
    const double sine = std::abs(std::sin(radians));
    const double cosine = std::abs(std::cos(radians));
    const int width = static_cast<int>(std::ceil(source.width * cosine + source.height * sine));
    const int height = static_cast<int>(std::ceil(source.height * cosine + source.width * sine));
    cv::Mat matrix = cv::getRotationMatrix2D(
        cv::Point2f((source.width - 1) / 2.0f, (source.height - 1) / 2.0f), angle, 1.0);
    matrix.at<double>(0, 2) += (width - source.width) / 2.0;
    matrix.at<double>(1, 2) += (height - source.height) / 2.0;
    return {{width, height}, matrix};
}

cv::Rect2d Rotation::bounds(const cv::Rect2d& box) const {
    // PDF edges start at zero; OpenCV places the first pixel center at zero.
    const auto center =
        matrix * cv::Vec3d(box.x + box.width / 2 - 0.5, box.y + box.height / 2 - 0.5, 1);
    const double w = std::abs(matrix(0, 0)) * box.width + std::abs(matrix(0, 1)) * box.height;
    const double h = std::abs(matrix(1, 0)) * box.width + std::abs(matrix(1, 1)) * box.height;
    return {center[0] + 0.5 - w / 2, center[1] + 0.5 - h / 2, w, h};
}

cv::Mat Rotation::apply(const cv::Mat& image) const {
    cv::Mat rotated;
    cv::warpAffine(image, rotated, matrix, size, cv::INTER_CUBIC, cv::BORDER_CONSTANT,
                   cv::Scalar(255, 255, 255));
    return rotated;
}

cv::Mat rotate_image(const cv::Mat& image, double angle) {
    return rotation(image.size(), angle).apply(image);
}

} // namespace parsing::rotate_pdf
