#include "pipeline/pdf_extract_tables.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <cairo/cairo-pdf.h>
#include <fstream>
#include <memory>
#include <sstream>

using namespace parsing::process_pdf;
using Json = nlohmann::ordered_json;

namespace {
void fixture(const fs::path& path, bool tables) {
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create(path.c_str(), 600, 400), cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                     cairo_destroy);
    for (int page = 0; page < 3; ++page) {
        cairo_set_source_rgb(context.get(), 1, 1, 1);
        cairo_paint(context.get());
        if (tables && page != 1) {
            cairo_set_source_rgb(context.get(), 0, 0, 0);
            cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                   CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(context.get(), 16);
            cairo_move_to(context.get(), 150, 210);
            cairo_show_text(context.get(), page == 0 ? "FIRST" : "LAST");
            cairo_set_line_width(context.get(), 1);
            cairo_rectangle(context.get(), 50, 50, 500, 300);
            cairo_stroke(context.get());
        }
        cairo_show_page(context.get());
    }
    ASSERT_EQ(cairo_status(context.get()), CAIRO_STATUS_SUCCESS);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS) << "Cannot write fixture";
}

Json capture_json(const fs::path& path, size_t workers = 2) {
    std::ostringstream output;
    const auto result = process_pdf(path, workers);
    write_result(output, result);
    return Json::parse(output.str());
}

TEST(ProcessPdf, SerializesStringsAndCountsRetainedPagesWithoutCells) {
    ProcessingResult sample(3);
    sample[0].kept = true;
    sample[2].kept = true;
    sample[2].tables = {{{"001", "quote\"", "line\nnext", "Текст"}}};
    std::ostringstream serialized;
    write_result(serialized, sample);
    EXPECT_EQ(Json::parse(serialized.str()),
              Json::array({{{"page", 2}, {"table", sample[2].tables.front()}}}));
}

TEST(ProcessPdf, PreservesFilteredPageOrderWithSerialAndParallelWorkers) {
    test_support::WorkingDirectory directory;
    const fs::path input = "scan with spaces;test.pdf";
    ASSERT_NO_FATAL_FAILURE(fixture(input, true));
    const auto tables = capture_json(input, 2);
    const auto expected = Json::parse(R"([
        {"page": 1, "table": [["FIRST"]]},
        {"page": 2, "table": [["LAST"]]}
    ])");
    EXPECT_EQ(tables, expected);
    EXPECT_FALSE(fs::exists("output"));
    EXPECT_EQ(capture_json(input, 1), tables);
}

TEST(ProcessPdf, BlankPdfProducesEmptyArrayWithoutOutputDirectory) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_FATAL_FAILURE(fixture("blank.pdf", false));
    EXPECT_EQ(capture_json("blank.pdf"), Json::array());
    EXPECT_FALSE(fs::exists("output"));
}

TEST(ProcessPdf, RejectsInvalidWorkerCounts) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_FATAL_FAILURE(fixture("blank.pdf", false));
    for (size_t workers : {0, 33}) {
        SCOPED_TRACE(workers);
        EXPECT_THROW(process_pdf("blank.pdf", workers), std::exception);
    }
}

TEST(ProcessPdf, RejectsInvalidPdfWithoutCreatingOutputDirectory) {
    test_support::WorkingDirectory directory;
    std::ofstream("invalid.pdf") << "not a PDF";
    EXPECT_THROW(process_pdf("invalid.pdf", 2), std::exception);
    EXPECT_FALSE(fs::exists("output"));
}
} // namespace
