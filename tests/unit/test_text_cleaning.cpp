#include "ocr/text_layer_pdf.h"
using namespace parsing::text_layer_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void test_border_cleaning() {
    cv::Mat source(500, 700, CV_8UC3, cv::Scalar::all(255));
    // Measured rule width excludes a ragged two-pixel fringe, as in the scan.
    line_detection::Result rules{{{{50, 40, 50, 450}, false, 0, 3},
                                  {{50, 40, 650, 40}, true, 0, 3}}};
    line_detection::draw(source, rules, cv::Scalar::all(0));
    for (int y = 55; y < 440; y += 17)
        cv::rectangle(source, {51, y, 2, 12}, cv::Scalar::all(80), cv::FILLED);
    for (int x = 70; x < 640; x += 23)
        cv::rectangle(source, {x, 41, 15, 2}, cv::Scalar::all(150), cv::FILLED);
    // Short divider belongs to a confirmed cell. Another short candidate is a
    // real pipe inside it; the short mask must NOT be dilated before selection.
    const cv::Rect cell(200, 150, 300, 180);
    line_detection::Result short_lines{{{{200, 150, 200, 329}, false, 0, 3},
                                        {{300, 200, 300, 245}, false, 0, 3}}};
    line_detection::draw(source, short_lines, cv::Scalar::all(0));
    cv::rectangle(source, {201, 170, 2, 130}, cv::Scalar::all(100), cv::FILLED);
    // Letters/numbers start just outside the bounded erasure corridor.
    cv::putText(source, "A1B2", {56, 120}, cv::FONT_HERSHEY_SIMPLEX, 1,
                cv::Scalar::all(0), 2);
    cv::putText(source, "42", {206, 195}, cv::FONT_HERSHEY_SIMPLEX, 1,
                cv::Scalar::all(0), 2);
    cv::line(source, {580, 350}, {580, 385}, cv::Scalar::all(0), 2);
    const auto original = source.clone();
    const auto mask = line_detection::rasterize(short_lines, source.size());
    const auto original_mask = mask.clone();
    const auto cleaned = clean_for_ocr(source, rules, mask, {cell});
    require(cv::norm(source, original, cv::NORM_INF) == 0, "Cleaning modified source");
    require(cv::norm(mask, original_mask, cv::NORM_INF) == 0, "Cleaning modified cell mask");
    for (const cv::Rect area : {cv::Rect(48, 45, 5, 400), cv::Rect(60, 38, 580, 5),
                               cv::Rect(198, 155, 5, 170)})
        require(cv::norm(cleaned(area), cv::Mat(area.size(), CV_8UC3, cv::Scalar::all(255)),
                         cv::NORM_INF) == 0, "Rule fringe survived");
    for (const cv::Rect area : {cv::Rect(54, 80, 140, 50), cv::Rect(204, 160, 70, 50),
                               cv::Rect(296, 196, 9, 54), cv::Rect(575, 345, 11, 46)})
        require(cv::norm(cleaned(area), original(area), cv::NORM_INF) == 0,
                "Adjacent text or legitimate pipe was erased");
    const auto no_rules = clean_for_ocr(source, {}, mask, {});
    require(cv::norm(no_rules, original, cv::NORM_INF) == 0,
            "Unconfirmed short strokes must remain untouched");
    // Slanted rules also need a margin, not just axis-aligned rectangles.
    cv::Mat slanted(500, 700, CV_8UC3, cv::Scalar::all(255));
    line_detection::Result slope{{{{100, 50, 107, 450}, false, -1, 2}}};
    cv::line(slanted, {100, 50}, {107, 450}, cv::Scalar::all(0), 3, cv::LINE_AA);
    const auto fixed = clean_for_ocr(slanted, slope,
                                    cv::Mat::zeros(slanted.size(), CV_8UC1), {});
    cv::Mat gray, dark;
    cv::cvtColor(fixed, gray, cv::COLOR_RGB2GRAY);
    cv::threshold(gray, dark, 200, 255, cv::THRESH_BINARY_INV);
    require(cv::countNonZero(dark) == 0, "Dark slanted rule fringe survived");
}

int main() {
    try {
        test_border_cleaning();
        cv::Mat grid(900, 1200, CV_8UC3, cv::Scalar(255, 255, 255));
        for (int y : {200, 400, 600}) cv::line(grid, {100, y}, {1100, y}, {0, 0, 0}, 3);
        for (int x : {100, 1100}) cv::line(grid, {x, 200}, {x, 600}, {0, 0, 0}, 3);
        cv::line(grid, {600, 400}, {600, 600}, {0, 0, 0}, 3);
        const auto detected = line_detection::detect(grid, {0.02, true});
        const auto cells = find_cells(line_detection::rasterize(detected, grid.size()));
        require(cells.size() == 3, "Must find two ordinary cells and one merged cell");
        require(find_cells(cv::Mat::zeros(grid.size(), CV_8UC1)).empty(), "Blank page has no cells");
        std::cout << "All text cleaning tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
