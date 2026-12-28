#include "ocr/cell_recognition.h"
#include "ocr/orientation_probe.h"
#include <cairo/cairo.h>
#include <gtest/gtest.h>
#include <memory>

namespace parsing::text_layer_pdf {
namespace {
using Turn = image::QuarterTurn;

cv::Mat crop(const char* text) {
    cv::Mat1b pixels(144, 480, uchar{255});
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_image_surface_create_for_data(pixels.data, CAIRO_FORMAT_A8, pixels.cols, pixels.rows,
                                            pixels.cols),
        cairo_surface_destroy);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> cr(cairo_create(surface.get()),
                                                          cairo_destroy);
    cairo_set_operator(cr.get(), CAIRO_OPERATOR_CLEAR);
    cairo_select_font_face(cr.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                           CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr.get(), 54);
    cairo_move_to(cr.get(), 40, 92);
    cairo_show_text(cr.get(), text);
    cairo_surface_flush(surface.get());
    EXPECT_EQ(cairo_status(cr.get()), CAIRO_STATUS_SUCCESS);
    return pixels;
}

TEST(OrientationOcr, ReadsGeneratedWordsAndNumbersInTheirOwnFrames) {
    WorkerOcr worker;
    struct Case {
        const char* text;
        Turn correction;
        TextAxis hint;
    };
    for (const auto& example : {Case{"Москва", Turn::clockwise, TextAxis::Vertical},
                                Case{"London", Turn::half, TextAxis::Horizontal},
                                Case{"12345", Turn::counterclockwise, TextAxis::Unknown},
                                Case{"Paper", Turn::identity, TextAxis::Vertical}}) {
        SCOPED_TRACE(example.text);
        const auto source =
            image::turn_image(crop(example.text), image::inverse(example.correction));
        const auto before = source.clone();
        const auto probe = probe_orientation(source, example.hint, worker, dpi);
        EXPECT_EQ(probe.correction, example.correction);
        EXPECT_EQ(probe.reason, ProbeReason::Decisive);
        EXPECT_TRUE(probe.calls == 2 || probe.calls == 4);
        if (example.hint == TextAxis::Unknown || example.correction == Turn::identity) {
            EXPECT_EQ(probe.calls, 4u);
        }
        EXPECT_EQ(cv::norm(source, before, cv::NORM_INF), 0);
    }
}

TEST(OrientationOcr, LeavesLazyWorkerReadyForNormalCellRecognition) {
    WorkerOcr worker;
    const auto empty = probe_orientation(crop(""), TextAxis::Unknown, worker, dpi);
    EXPECT_EQ(empty.calls, 0u);
    EXPECT_FALSE(empty.correction);
    EXPECT_FALSE(worker.initialized());

    auto& engine = worker.engine();
    engine.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    const auto probe = probe_orientation(crop("808"), TextAxis::Horizontal, worker, 240);
    EXPECT_FALSE(probe.correction);
    EXPECT_EQ(probe.calls, 4u);
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    EXPECT_EQ(engine.GetInputImage(), nullptr);

    const auto page = crop("12345");
    CellStats stats;
    cv::Rect bounds;
    const auto words =
        recognize_cells(page, {}, {{{{}, page.size()}, false, &bounds}}, worker, dpi, stats);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words.front().text, "12345");
    EXPECT_FALSE(bounds.empty());
    EXPECT_EQ(stats.calls, 1u);
    EXPECT_EQ(stats.retries, 0u);
    EXPECT_EQ(&engine, &worker.engine());
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    EXPECT_EQ(engine.GetInputImage(), nullptr);
}
} // namespace
} // namespace parsing::text_layer_pdf
