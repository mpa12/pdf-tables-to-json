#include "tables/table_rotation.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace parsing::tables_to_json {
namespace {
cv::Rect table_crop(const std::vector<GridCell>& cells, cv::Size size, double scale,
                    cv::Rect2d& bounds) {
    const cv::Rect page({}, size);
    cv::Rect crop;
    for (const auto& cell : cells) {
        bounds |= cell.bounds;
        crop |= cell.interior & page;
    }
    // Snap only the crop, outwards. Contour interiors can extend past the
    // centerlines, and bounds can include part of a rule outside the interior.
    const auto pixel = [scale](double point, int limit) {
        if (!std::isfinite(point)) throw std::invalid_argument("Invalid table bounds");
        return std::clamp(point / scale, 0.0, static_cast<double>(limit));
    };
    const int left = cvFloor(pixel(bounds.x, size.width));
    const int top = cvFloor(pixel(bounds.y, size.height));
    const int right = cvCeil(pixel(bounds.br().x, size.width));
    const int bottom = cvCeil(pixel(bounds.br().y, size.height));
    crop |= cv::Rect(left, top, right - left, bottom - top);
    if (crop.empty()) throw std::invalid_argument("Table has no visible crop");
    return crop;
}
} // namespace

TableFrame rotate_table(const Grid& source, size_t group, const cv::Mat& binary,
                        const cv::Mat& gray, image::QuarterTurn correction, double dpi) {
    if (binary.empty() || binary.size() != gray.size() || !std::isfinite(dpi) || dpi <= 0)
        throw std::invalid_argument("Expected aligned page images and positive DPI");
    const auto& cells = source.at(group);
    const double scale = pdf::points_per_pixel(dpi);
    cv::Rect2d bounds;
    const auto crop = table_crop(cells, gray.size(), scale, bounds);
    TableFrame frame{group,
                     bounds,
                     crop,
                     correction,
                     scale,
                     image::turn_image(binary(crop), correction),
                     image::turn_image(gray(crop), correction),
                     cells};
    const auto origin = cv::Point2d(crop.tl()) * scale;
    const auto extent = cv::Size2d(crop.size()) * scale;
    const auto local_box = [&](cv::Rect2d box) {
        return image::turn_box(box - origin, extent, correction);
    };
    for (auto& cell : frame.cells) {
        const auto visible = cell.interior & crop;
        cell.interior = visible.empty()
                            ? cv::Rect()
                            : image::turn_rect(visible - crop.tl(), crop.size(), correction);
        cell.ocr_bounds = {};
        cell.bounds = local_box(cell.bounds);
        for (auto& word : cell.words) {
            const auto box =
                local_box({word.left, word.top, word.right - word.left, word.bottom - word.top});
            word.left = box.x;
            word.top = box.y;
            word.right = box.br().x;
            word.bottom = box.br().y;
        }
    }
    index_cells(frame.cells);
    return frame;
}

cv::Rect TableFrame::page_rect(cv::Rect local) const {
    if (local.empty()) return {};
    const auto size = image::turned_size(crop.size(), correction);
    return image::turn_rect(local, size, image::inverse(correction)) + crop.tl();
}

cv::Rect2d TableFrame::page_box(cv::Rect2d local) const {
    const auto extent = image::turned_size(cv::Size2d(crop.size()) * scale, correction);
    return image::turn_box(local, extent, image::inverse(correction)) +
           cv::Point2d(crop.tl()) * scale;
}
} // namespace parsing::tables_to_json
