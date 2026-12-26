#pragma once
#include "debug/page_trace.h"
#include "debug/stage_pdf.h"
#include <array>

namespace parsing::debug {
// The palette also supplies the fixed line and outline colors.
struct Color {
    int r, g, b;
    void paint(cairo_t* cr, double alpha = 1) const {
        cairo_set_source_rgba(cr, r / 255., g / 255., b / 255., alpha);
    }
    cv::Scalar bgr() const { return cv::Scalar(b, g, r); }
};
inline constexpr Color blue{42, 120, 214}, orange{235, 104, 52}, green{0, 131, 0},
    purple{98, 80, 214}, red{227, 73, 72};
inline constexpr std::array<Color, 8> palette{
    blue,   orange, Color{27, 175, 122}, Color{237, 161, 0}, Color{232, 123, 164}, green,
    purple, red};

class GeometryPdf {
  public:
    explicit GeometryPdf(const std::filesystem::path& run);
    void append(const cv::Mat& aligned, const CandidateTrace& winner,
                const tables_to_json::Grid& grid, const std::string& status);
    void publish(int expected_pages = -1);

  private:
    void append_tables(const cv::Mat& aligned, const tables_to_json::Grid& grid,
                       const tables_to_json::GroupConfidence& confidence,
                       const std::string& status);
    StagePdf detected_, repaired_, tables_, rows_, columns_, cells_;
};
} // namespace parsing::debug
