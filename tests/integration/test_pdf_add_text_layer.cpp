#include "debug/ocr_trace.h"
#include "ocr/column_profile.h"
#include "ocr/pdf_add_text_layer.h"
#include "support/working_directory.h"
#include <cairo/cairo-pdf.h>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>
#include <opencv2/imgproc.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include <sstream>
#include <memory>

using namespace parsing::text_layer_pdf;

namespace {
using SurfaceOwner = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using ContextOwner = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

class TextLayerMerge : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;
    const fs::path directory = fs::current_path();

    void create_regions(size_t layer_count) {
        SurfaceOwner layers(cairo_pdf_surface_create("dense-regions.pdf", 600, 900),
                            cairo_surface_destroy);
        ContextOwner context(cairo_create(layers.get()), cairo_destroy);
        cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context.get(), 10);
        for (size_t i = 0; i < layer_count; ++i) {
            cairo_move_to(context.get(), 20 + (i % 5) * 110, 20 + (i / 5) * 14);
            const auto label = "LAYER" + std::to_string(1000 + i);
            cairo_show_text(context.get(), label.c_str());
            cairo_show_page(context.get());
        }
        context.reset();
        cairo_surface_finish(layers.get());
        ASSERT_EQ(cairo_surface_status(layers.get()), CAIRO_STATUS_SUCCESS);
    }
};

TEST_F(TextLayerMerge, PreservesAllDenseLayersAndCoordinates) {
    // Hundreds of overlays used to exceed readers' Form XObject nesting limit.
    constexpr size_t layer_count = 300;
    ASSERT_NO_FATAL_FAILURE(create_regions(layer_count));
    const auto merged = merge_regions("dense-regions.pdf", layer_count, directory, "dense");
    std::unique_ptr<poppler::document> dense(poppler::document::load_from_file(merged.string()));
    ASSERT_NE(dense, nullptr);
    ASSERT_EQ(dense->pages(), 1);
    std::unique_ptr<poppler::page> page(dense->create_page(0));
    ASSERT_NE(page, nullptr);
    const auto bytes = page->text().to_utf8();
    const std::string text(bytes.begin(), bytes.end());
    EXPECT_THAT(page->text_list(), testing::SizeIs(layer_count));
    for (size_t i = 0; i < layer_count; ++i) {
        const auto label = "LAYER" + std::to_string(1000 + i);
        ASSERT_THAT(text, testing::HasSubstr(label));
        EXPECT_EQ(text.find(label, text.find(label) + 1), std::string::npos)
            << "Dense merge duplicated " << label;
    }
    for (const auto& word : page->text_list()) {
        const auto word_bytes = word.text().to_utf8();
        const size_t i =
            std::stoul(std::string(word_bytes.begin(), word_bytes.end()).substr(5)) - 1000;
        const auto box = word.bbox();
        const double x = 20 + (i % 5) * 110, baseline = 20 + (i / 5) * 14;
        EXPECT_LT(std::abs(box.left() - x), 2);
        EXPECT_GT(box.top(), baseline - 14);
        EXPECT_LT(box.bottom(), baseline + 4);
    }
    EXPECT_EQ(page->page_rect().width(), 600);
    EXPECT_EQ(page->page_rect().height(), 900);
}

TEST_F(TextLayerMerge, RejectsEmptyMerge) {
    // Zero regions are rejected before the input is opened; no PDF fixture is needed.
    EXPECT_THAT(
        [&] { merge_regions("missing-regions.pdf", 0, directory, "empty"); },
        testing::ThrowsMessage<std::runtime_error>(testing::StrEq("No region pages to merge.")));
    EXPECT_TRUE(fs::is_empty(directory));
}

TEST_F(TextLayerMerge, MergesSingleAndOddLayerCounts) {
    ASSERT_NO_FATAL_FAILURE(create_regions(3));
    for (size_t count : {size_t(1), size_t(3)}) {
        SCOPED_TRACE(count);
        const auto path =
            merge_regions("dense-regions.pdf", count, directory, "small-" + std::to_string(count));
        std::unique_ptr<poppler::document> small(poppler::document::load_from_file(path.string()));
        ASSERT_NE(small, nullptr);
        std::unique_ptr<poppler::page> page(small->create_page(0));
        ASSERT_NE(page, nullptr);
        EXPECT_THAT(page->text_list(), testing::SizeIs(count));
    }
}

class TextLayerPdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        SurfaceOwner raster(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1200, 900),
                            cairo_surface_destroy);
        ContextOwner context(cairo_create(raster.get()), cairo_destroy);
        auto* cr = context.get();
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_line_width(cr, 3);
        for (int y : {200, 400, 600}) {
            cairo_move_to(cr, 100, y);
            cairo_line_to(cr, 1100, y);
        }
        for (int x : {100, 1100}) {
            cairo_move_to(cr, x, 200);
            cairo_line_to(cr, x, 600);
        }
        cairo_move_to(cr, 600, 400);
        cairo_line_to(cr, 600, 600);
        cairo_stroke(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 50);
        const auto text = [&](int x, int y, const char* value) {
            cairo_move_to(cr, x, y);
            cairo_show_text(cr, value);
        };
        text(100, 100, "OUTSIDE TITLE");
        text(150, 300, "MERGED HEADER");
        text(150, 520, "12345");
        text(650, 520, "67890");
        context.reset();
        SurfaceOwner pdf(cairo_pdf_surface_create("fixture.pdf", 288, 216), cairo_surface_destroy);
        ContextOwner pdf_context(cairo_create(pdf.get()), cairo_destroy);
        cr = pdf_context.get();
        cairo_scale(cr, 72.0 / dpi, 72.0 / dpi);
        cairo_set_source_surface(cr, raster.get(), 0, 0);
        cairo_paint(cr);
        cairo_show_page(cr);
        cairo_identity_matrix(cr);
        cairo_pdf_surface_set_size(pdf.get(), 144, 216);
        cairo_show_page(cr);
        pdf_context.reset();
        cairo_surface_finish(pdf.get());
        ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    }
};

TEST_F(TextLayerPdf, PreservesAppearanceAndAddsAlignedText) {
    process_pdf("fixture.pdf", "eng");
    std::unique_ptr<poppler::document> source(poppler::document::load_from_file("fixture.pdf"));
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/text_layer_docs/fixture.pdf"));
    ASSERT_NE(source, nullptr);
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(source->pages(), 2);
    ASSERT_EQ(result->pages(), 2);
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_rgb24);
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        std::unique_ptr<poppler::page> before(source->create_page(i)),
            after(result->create_page(i));
        ASSERT_NE(before, nullptr);
        ASSERT_NE(after, nullptr);
        auto a = renderer.render_page(before.get(), dpi, dpi);
        auto b = renderer.render_page(after.get(), dpi, dpi);
        ASSERT_TRUE(a.is_valid());
        ASSERT_TRUE(b.is_valid());
        ASSERT_EQ(a.width(), b.width());
        ASSERT_EQ(a.height(), b.height());
        for (int y = 0; y < a.height(); ++y) {
            EXPECT_TRUE(std::equal(a.const_data() + y * a.bytes_per_row(),
                                   a.const_data() + y * a.bytes_per_row() + a.width() * 3,
                                   b.const_data() + y * b.bytes_per_row()))
                << "Original appearance changed at row " << y;
        }
        const auto utf8 = after->text().to_utf8();
        const std::string content(utf8.begin(), utf8.end());
        SCOPED_TRACE(content);
        if (i == 0) {
            for (const auto* expected : {"OUTSIDE", "MERGED", "12345", "67890"}) {
                ASSERT_THAT(content, testing::HasSubstr(expected));
                EXPECT_EQ(content.find(expected, content.find(expected) + 1), std::string::npos)
                    << "OCR text duplicated: " << expected;
            }
            bool aligned = false;
            for (const auto& word : after->text_list()) {
                const auto bytes = word.text().to_utf8();
                if (std::string(bytes.begin(), bytes.end()) == "67890") {
                    const auto box = word.bbox();
                    aligned = box.left() > 150 && box.left() < 165 && box.top() > 110 &&
                              box.bottom() < 130;
                }
            }
            EXPECT_TRUE(aligned) << "Cell text coordinates shifted";
        } else {
            EXPECT_EQ(content.find_first_not_of(" \t\r\n\f"), std::string::npos);
        }
    }
}

TEST_F(TextLayerPdf, RejectsOverwrite) {
    const fs::path output = "output/text_layer_docs/fixture.pdf";
    const std::string sentinel = "existing output must survive\n";
    fs::create_directories(output.parent_path());
    {
        std::ofstream file(output, std::ios::binary);
        file << sentinel;
        file.close();
        ASSERT_TRUE(file.good());
    }
    EXPECT_THROW(process_pdf("fixture.pdf", "eng"), std::exception);
    std::ifstream file(output, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), sentinel);
}
} // namespace

TEST(TextLayerImage, RecognizesOutlinedNumberBesideEmptyRuledCell) {
    cv::Mat page(500, 900, CV_8UC3, cv::Scalar::all(255));
    cv::rectangle(page, {80, 120, 740, 200}, cv::Scalar::all(0), 5, cv::LINE_AA);
    cv::line(page, {450, 120}, {450, 319}, cv::Scalar::all(0), 1, cv::LINE_AA);
    cv::putText(page, "12345", {105, 240}, cv::FONT_HERSHEY_SIMPLEX, 2, cv::Scalar::all(0), 3);
    const auto original = page.clone();
    tesseract::TessBaseAPI engine;
    ASSERT_EQ(engine.Init(nullptr, "eng", tesseract::OEM_LSTM_ONLY), 0);
    const auto words = recognize_image(page, engine);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words.front().text, "12345");
    EXPECT_EQ(cv::norm(page, original, cv::NORM_INF), 0);
}

TEST(TextLayerImage, ReadsDigitsAfterCleaningUnevenBrokenBorderAtMultipleResolutions) {
    tesseract::TessBaseAPI engine;
    ASSERT_EQ(engine.Init(nullptr, "eng", tesseract::OEM_LSTM_ONLY), 0);
    const cv::Rect cell(35, 35, 430, 200);
    cv::Mat geometry = cv::Mat::zeros(270, 500, CV_8U);
    cv::rectangle(geometry, cell, 255);
    for (int resolution : {150, 300, 600}) {
        SCOPED_TRACE(resolution);
        cv::Mat gray = 255 - geometry;
        const int width = resolution == 600 ? 5 : 3;
        gray(cv::Rect(35, 75, width, 100)).setTo(0);
        gray(cv::Rect(35, 108, width, 3)).setTo(255);
        cv::putText(gray, "12345", {82, 155}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
        gray.setTo(255, border_erase_mask(gray, geometry, {cell}, resolution));
        const auto words = recognize_cells(gray, {{cell, false}}, engine, resolution);
        ASSERT_EQ(words.size(), 1u);
        EXPECT_EQ(words.front().text, "12345");
    }
}

TEST(TextLayerImage, RetriesAmbiguousGlyphAndPreservesPageOffsets) {
    tesseract::TessBaseAPI engine;
    ASSERT_EQ(engine.Init(nullptr, "rus+eng", tesseract::OEM_LSTM_ONLY), 0);
    engine.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    const cv::Rect cell(50, 20, 820, 240);
    for (const std::string label : {"", "Ж", "1", "-", "123,45", "25.12.2025", "AB-1234", "Москва",
                                    "Цена товара", "Первая строка\nВторая строка",
                                    "Описание товара и условия\nхранения на складе\nдо конца года",
                                    "мелкий текст", "Цена Price"}) {
        for (int size : {28, 36, 44}) {
            SCOPED_TRACE(testing::Message() << label << ": " << size);
            const int height = label == "мелкий текст" ? size / 2 : size;
            cv::Mat page(280, 900, CV_8UC4, cv::Scalar::all(255));
            SurfaceOwner surface(cairo_image_surface_create_for_data(page.data, CAIRO_FORMAT_RGB24,
                                                                     page.cols, page.rows,
                                                                     page.step),
                                 cairo_surface_destroy);
            ContextOwner cr(cairo_create(surface.get()), cairo_destroy);
            cairo_select_font_face(cr.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                   CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr.get(), height);
            std::istringstream lines(label);
            int y = 85;
            for (std::string line; std::getline(lines, line);) {
                cairo_move_to(cr.get(), 110, y);
                cairo_show_text(cr.get(), line.c_str());
                y += int(height * 1.4);
            }
            cairo_surface_flush(surface.get());
            cv::Mat gray;
            cv::cvtColor(page, gray, cv::COLOR_BGRA2GRAY);
            cv::threshold(gray, gray, 180, 255, cv::THRESH_BINARY);
            parsing::debug::CellTrace trace;
            CellRegion region{cell};
            region.trace = &trace;
            size_t calls;
            const auto words = recognize_cells(gray, {region}, engine, dpi, calls);
            ASSERT_EQ(calls, trace.attempts.size());
            if (label != "Ж") {
                EXPECT_EQ(calls, label.empty() ? 0u : 1u);
            } else if (size == 28) {
                EXPECT_EQ(calls, 2u);
            } else {
                // Confidence for the larger isolated glyph varies across Tesseract versions.
                ASSERT_FALSE(trace.attempts.empty());
                const auto& first = trace.attempts.front();
                EXPECT_EQ(calls > 1, first.doubtful);
                if (calls > 1) {
                    const auto& retry = trace.attempts[1];
                    const bool confirmed =
                        !retry.below_confidence && !retry.text.empty() && retry.text == first.text;
                    EXPECT_EQ(calls, confirmed ? 2u : 3u);
                }
            }
            EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
            std::string actual;
            for (const auto& word : words) {
                if (!actual.empty()) actual += ' ';
                actual += word.text;
            }
            auto expected = label;
            std::replace(expected.begin(), expected.end(), '\n', ' ');
            // An isolated Cyrillic letter is ambiguous with the bilingual models.
            if (label == "Ж")
                EXPECT_FALSE(actual.empty());
            else
                EXPECT_EQ(actual, expected);
            if (label == "1" || label == "-") {
                ASSERT_EQ(words.size(), 1u);
                const auto ink = cv::boundingRect(gray < 225);
                EXPECT_NEAR(words.front().left, ink.x * 72.0 / dpi, 1);
                EXPECT_NEAR(words.front().top, ink.y * 72.0 / dpi, 1);
            }
        }
    }
}

class CellRecognition : public testing::Test {
  protected:
    tesseract::TessBaseAPI engine;
    void SetUp() override {
        ASSERT_EQ(engine.Init(nullptr, "eng", tesseract::OEM_LSTM_ONLY), 0);
        engine.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    }
};

TEST(CellWorker, DefersInitializationForBlankAndEdgeOnlyCellsAndReusesOneEngine) {
    WorkerOcr worker;
    cv::Mat page(100, 360, CV_8U, cv::Scalar(255));
    page.row(0).setTo(0);
    cv::Rect bounds(1, 1, 2, 2);
    const std::vector<CellRegion> cells{{{{}, page.size()}, false, &bounds}};
    CellStats stats{7, 3, 2, 1, 1};
    EXPECT_TRUE(recognize_cells(page, page, cells, worker, dpi, stats).empty());
    EXPECT_FALSE(worker.initialized());
    EXPECT_TRUE(bounds.empty());
    EXPECT_EQ(stats.calls, 0u);
    EXPECT_EQ(stats.retries, 0u);
    EXPECT_EQ(stats.retried_cells, 0u);
    EXPECT_EQ(stats.recognized_pale_cells, 0u);
    EXPECT_EQ(stats.changed_retry_cells, 0u);

    page.setTo(255);
    cv::putText(page, "12345", {40, 75}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    const auto first = recognize_cells(page, page, cells, worker, dpi, stats);
    ASSERT_TRUE(worker.initialized());
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first.front().text, "12345");
    EXPECT_FALSE(bounds.empty());
    auto& engine = worker.engine();
    engine.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    const auto next = recognize_cells(page, page, cells, worker, dpi, stats);
    EXPECT_EQ(&worker.engine(), &engine);
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    EXPECT_EQ(engine.GetInputImage(), nullptr);
    ASSERT_EQ(next.size(), 1u);
    EXPECT_EQ(next.front().text, first.front().text);
}

TEST(CellWorker, ClearsFailedRetryAndReadsADifferentPageWithoutStaleResults) {
    WorkerOcr worker;
    auto& engine = worker.engine();
    engine.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    cv::Mat page(100, 360, CV_8U, cv::Scalar(255));
    cv::putText(page, "12345", {40, 75}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    page.row(0).setTo(0); // A frame remnant forces a retry, even for clear text.
    const std::vector<CellRegion> cells{{{{}, page.size()}}};
    CellStats stats;
    const auto first = recognize_cells(page, {}, cells, worker, dpi, stats);
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first.front().text, "12345");
    EXPECT_EQ(stats.calls, 1u);
    EXPECT_EQ(stats.retries, 0u);

    // Only the retry needs the gray page. Its short ROI fails after the first pass.
    const auto short_gray = page.rowRange(0, 50);
    EXPECT_THROW((void)recognize_cells(page, short_gray, cells, worker, dpi, stats), cv::Exception);
    EXPECT_EQ(stats.retried_cells, 1u);
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    EXPECT_EQ(engine.GetInputImage(), nullptr);

    page.setTo(255);
    cv::putText(page, "67890", {80, 75}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    const auto next = recognize_cells(page, page, cells, worker, dpi, stats);
    ASSERT_EQ(next.size(), 1u);
    EXPECT_EQ(next.front().text, "67890");
    EXPECT_EQ(stats.retried_cells, 0u);
    EXPECT_EQ(&worker.engine(), &engine);
}

TEST_F(CellRecognition, ConfirmingARetryDoesNotCountAsChangingTheReading) {
    cv::Mat page(100, 360, CV_8U, cv::Scalar(255));
    cv::putText(page, "12345", {40, 75}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    page.row(0).setTo(0); // Force a border retry without changing the digits.
    CellStats stats;
    const auto words = recognize_cells(page, page, {{{{}, page.size()}}}, engine, dpi, stats);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words.front().text, "12345");
    EXPECT_EQ(stats.retried_cells, 1u);
    EXPECT_EQ(stats.retries, 1u);
    EXPECT_EQ(stats.changed_retry_cells, 0u);
    EXPECT_EQ(stats.recognized_pale_cells, 0u);
}

TEST_F(CellRecognition, RestoresPageStateAfterFailureFollowingAValidReading) {
    cv::Mat page(100, 360, CV_8U, cv::Scalar(255));
    cv::putText(page, "12345", {40, 75}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    const CellRegion valid{{{}, page.size()}, false};
    const CellRegion invalid{{0, 90, 100, 20}, false};
    std::vector<parsing::tables_to_json::Word> words;
    EXPECT_THROW(words = recognize_cells(page, {valid, invalid}, engine, dpi), cv::Exception);
    EXPECT_TRUE(words.empty());
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    EXPECT_EQ(engine.GetInputImage(), nullptr);
    words = recognize_cells(page, {valid}, engine, dpi);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words.front().text, "12345");
}

TEST_F(CellRecognition, RecoversSmallDigitsFromGrayAndStopsAfterTwoRetries) {
    cv::Mat gray(150, 360, CV_8U, cv::Scalar(255));
    const cv::Rect cell(80, 40, 220, 90);
    cv::putText(gray, "12345", {130, 90}, cv::FONT_HERSHEY_SIMPLEX, 0.65, 0, 1, cv::LINE_AA);
    const auto ink = cv::boundingRect(gray < 225);
    cv::Mat degraded = gray.clone();
    // Simulate connected strokes after thresholding, keeping the same ink extent.
    degraded(ink).setTo(0);
    CellStats stats;
    cv::Rect crop;
    ColumnProfile profile;
    profile.observe("567", 1);
    // With no retry source the degraded pale cell contributes no accepted word.
    EXPECT_TRUE(recognize_cells(degraded, {}, {{cell, true}}, engine, dpi, stats).empty());
    EXPECT_EQ(stats.calls, 1u);
    EXPECT_EQ(stats.recognized_pale_cells, 0u);
    EXPECT_EQ(stats.changed_retry_cells, 0u);
    const auto words =
        recognize_cells(degraded, gray, {{cell, true, &crop, &profile, 2}}, engine, dpi, stats);
    // Even a recovered, confident number cannot supply the second profile vote.
    EXPECT_EQ(profile.type(), Content::Unknown);
    EXPECT_EQ(crop & cell, crop);
    EXPECT_EQ(crop & ink, ink);
    EXPECT_LT(crop.area(), cell.area());
    EXPECT_EQ(stats.calls, 3u);
    EXPECT_EQ(stats.retries, 2u);
    EXPECT_EQ(stats.retried_cells, 1u);
    EXPECT_EQ(stats.recognized_pale_cells, 1u);
    EXPECT_EQ(stats.changed_retry_cells, 1u);
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words.front().text, "12345");
    EXPECT_NEAR(words.front().left, ink.x * 72.0 / dpi, 1);
    EXPECT_NEAR(words.front().top, ink.y * 72.0 / dpi, 1);
    EXPECT_NEAR(words.front().right, ink.br().x * 72.0 / dpi, 1);
    EXPECT_NEAR(words.front().bottom, ink.br().y * 72.0 / dpi, 1);
}

TEST_F(CellRecognition, UsesOnlyConfidentFirstPassVotesAndRestoresEngine) {
    ASSERT_TRUE(engine.SetVariable("tessedit_char_whitelist", "0123456789-"));
    cv::Mat gray(300, 360, CV_8U, cv::Scalar(255));
    ColumnProfile profile;
    std::vector<CellRegion> cells;
    for (int i = 0; i < 3; ++i) {
        cv::putText(gray, "12345", {80, 65 + i * 100}, cv::FONT_HERSHEY_SIMPLEX, 1.3, 0, 2,
                    cv::LINE_AA);
        cells.push_back({{0, i * 100, 360, 100}, false, nullptr, &profile, size_t(i)});
    }
    CellStats stats;
    const auto words = recognize_cells(gray, gray, cells, engine, dpi, stats);
    ASSERT_EQ(words.size(), 3u);
    EXPECT_EQ(profile.type(), Content::Integer);
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
    EXPECT_STREQ(engine.GetStringVariable("tessedit_char_whitelist"), "0123456789-");
}

TEST_F(CellRecognition, RequiresImageAgreementToRetryAnAmbiguousNumber) {
    ColumnProfile profile;
    profile.observe("145", 1);
    profile.observe("456", 2);
    const cv::Rect cell(0, 0, 360, 100);
    for (const auto& [cleaned, original, scale] :
         std::vector<std::tuple<std::string, std::string, double>>{{"1234S", "12345", 0.7},
                                                                   {"123B5", "12385", 1.6}}) {
        // Simulate a glyph distorted in the binary pass but clear in the gray crop.
        cv::Mat binary(cell.size(), CV_8U, cv::Scalar(255)), gray = binary.clone();
        cv::putText(binary, cleaned, {60, 65}, cv::FONT_HERSHEY_SIMPLEX, scale, 0, 2, cv::LINE_AA);
        cv::putText(gray, original, {60, 65}, cv::FONT_HERSHEY_SIMPLEX, scale, 0, 2, cv::LINE_AA);
        CellStats stats;
        const auto words = recognize_cells(binary, gray, {{cell, false, nullptr, &profile, 3}},
                                           engine, dpi, stats);
        ASSERT_EQ(words.size(), 1u);
        EXPECT_EQ(words.front().text, original);
        EXPECT_EQ(stats.retries, 2u);
        EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
        EXPECT_STREQ(engine.GetStringVariable("tessedit_char_whitelist"), "");
    }
}

TEST_F(CellRecognition, DefersContextualRetryUntilTwoLaterRowsVote) {
    cv::Mat binary(300, 360, CV_8U, cv::Scalar(255));
    // Distort just the first row in the cleaned image. The original says 12385.
    for (int y : {165, 265})
        cv::putText(binary, "12345", {60, y}, cv::FONT_HERSHEY_SIMPLEX, 1.3, 0, 2, cv::LINE_AA);
    cv::Mat gray = binary.clone();
    cv::putText(binary, "123B5", {60, 65}, cv::FONT_HERSHEY_SIMPLEX, 1.7, 0, 2, cv::LINE_AA);
    cv::putText(gray, "12385", {60, 65}, cv::FONT_HERSHEY_SIMPLEX, 1.7, 0, 2, cv::LINE_AA);
    for (int votes : {1, 2}) {
        SCOPED_TRACE(votes);
        ColumnProfile profile;
        std::vector<CellRegion> cells;
        for (int row = 0; row <= votes; ++row)
            cells.push_back({{0, row * 100, 360, 100}, false, nullptr, &profile, size_t(row)});
        CellStats stats;
        const auto words = recognize_cells(binary, gray, cells, engine, dpi, stats);
        ASSERT_EQ(words.size(), cells.size());
        EXPECT_EQ(profile.type(), votes == 1 ? Content::Unknown : Content::Integer);
        EXPECT_EQ(stats.retried_cells, votes == 1 ? 0u : 1u);
        EXPECT_EQ(stats.retries, votes == 1 ? 0u : 2u);
        EXPECT_EQ(stats.changed_retry_cells, votes == 1 ? 0u : 1u);
        EXPECT_EQ(stats.recognized_pale_cells, 0u);
        // With only one vote, keep the literal cleaned reading. It is not the
        // ground truth for the gray source and must not be silently corrected.
        EXPECT_EQ(words.front().text, votes == 1 ? "123B5" : "12385");
        for (size_t i = 1; i < words.size(); ++i) EXPECT_EQ(words[i].text, "12345");
    }
}

TEST_F(CellRecognition, SharedPageMatchesIndependentRectanglesAndSkipsBlankCells) {
    cv::Mat storage(340, 900, CV_8U, cv::Scalar(255));
    auto page = storage(cv::Rect(13, 9, 831, 316));
    const std::vector<CellRegion> cells{
        {{10, 10, 380, 120}, false}, {{410, 10, 380, 120}, false}, {{410, 160, 380, 120}, false}};
    cv::putText(page, "12345", {40, 90}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    cv::putText(page, "67890", {445, 240}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3);
    CellStats stats;
    const auto batch = recognize_cells(page, page, cells, engine, dpi, stats);
    ASSERT_EQ(batch.size(), 2u);
    EXPECT_EQ(stats.calls - stats.retries, 2u);
    for (size_t i = 0; i < batch.size(); ++i) {
        const auto single = recognize_cells(page, {cells[i * 2]}, engine, dpi);
        ASSERT_EQ(single.size(), 1u);
        EXPECT_EQ(batch[i].text, single[0].text);
        EXPECT_EQ(batch[i].left, single[0].left);
        EXPECT_EQ(batch[i].top, single[0].top);
        EXPECT_EQ(batch[i].right, single[0].right);
        EXPECT_EQ(batch[i].bottom, single[0].bottom);
    }
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
}
