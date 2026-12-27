#pragma once
#include "tables/pdf_extract_tables_from_text_layer.h"

namespace test_support::vector_grid {
// Synthetic input only. Coordinates before the object transform are in PDF user space.
enum class Paint { stroke, fill, hidden, clipped, image };
struct Primitive {
    Paint paint;
    cv::Point2d a, b; // Segment ends or opposite corners of a filled rectangle.
    double width = 1;
    cv::Matx23d transform = cv::Matx23d::eye();
};
struct Page {
    cv::Rect2d crop; // Effective page box in bottom-left PDF coordinates.
    int clockwise = 0;
    std::vector<Primitive> objects;
};
// No value means that the entire page needs the raster pipeline.
[[nodiscard]] std::optional<parsing::tables_to_json::Grid> reconstruct(const Page& page);
} // namespace test_support::vector_grid
