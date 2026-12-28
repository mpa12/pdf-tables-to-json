#include "pipeline/pdf_extract_tables_debug.h"
#include "debug/trace_pdf.h"
#include "debug/report.h"
#include "debug/stage_pdf.h"
#include "pdf/raster_writer.h"
#include "pdf/render.h"
#include <gmock/gmock.h>
#include <opencv2/imgproc.hpp>
#include "support/pdf_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <poppler-document.h>
#include <sstream>

using namespace parsing::process_pdf_debug;

namespace {
std::string read_bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    return std::string(std::istreambuf_iterator<char>(input), {});
}

TEST(ProcessPdfDebug, TracesBothCandidatesAndRejectedPagesWithoutChangingExtraction) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    const fs::path input = "mixed.pages.pdf";
    pdf::Surface surface(cairo_pdf_surface_create(input.c_str(), 144, 120), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, 12, 24);
    cairo_line_to(cr, 132, 24);
    cairo_stroke(cr);
    cairo_show_page(cr); // A lone rule: early rejection, no adaptive pass.
    for (int shade : {205, 0}) {
        cv::Mat scan(480, 800, CV_8U, cv::Scalar(255));
        cv::rectangle(scan, {80, 60}, {720, 420}, shade, 3);
        cv::line(scan, {400, 60}, {400, 420}, shade, 3);
        cv::line(scan, {80, 240}, {720, 240}, shade, 3);
        // Also trigger the adaptive pass on the dark grid. The fixed grid wins the tie.
        cv::line(scan, {90, 30}, {710, 30}, 205, 2);
        scan.at<uchar>(20, 20) = 0;
        pdf::append_page(surface.get(), cr, scan, 192, 115.2);
    }
    cairo_pdf_surface_set_size(surface.get(), 360, 240);
    cairo_rotate(cr, 3 * CV_PI / 180);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 24, 20, 300, 180);
    cairo_move_to(cr, 174, 20);
    cairo_line_to(cr, 174, 200);
    cairo_move_to(cr, 24, 110);
    cairo_line_to(cr, 324, 110);
    cairo_stroke(cr);
    cairo_set_font_size(cr, 18);
    cairo_move_to(cr, 46, 65);
    cairo_show_text(cr, "0012");
    cairo_move_to(cr, 240, 175);
    cairo_text_path(cr, "12345"); // OCR, not a native word.
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));

    const auto plain = process_pdf::process_pdf(input, 1);
    EXPECT_FALSE(fs::exists("output"));
    const auto traced = debug::trace_pdf(input);
    ASSERT_EQ(plain.size(), 4u);
    ASSERT_EQ(traced.size(), plain.size());
    for (size_t i = 0; i < plain.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(traced[i].kept, i != 0);
        EXPECT_EQ(traced[i].kept, plain[i].kept);
        EXPECT_EQ(traced[i].tables, plain[i].tables);
        EXPECT_EQ(traced[i].stats.omitted_words, plain[i].stats.omitted_words);
    }
    ASSERT_FALSE(traced[3].tables.empty());

    const fs::path run = "output/debug/mixed.pages";
    const auto pages = nlohmann::json::parse(read_bytes(run / "report.json")).at("pages");
    ASSERT_EQ(pages.size(), 4u);
    EXPECT_EQ(pages[0].at("adaptiveEvaluated"), false);
    EXPECT_EQ(pages[0].at("reconstructed"), false);
    EXPECT_EQ(pages[1].at("gridMethod"), "adaptive");
    EXPECT_EQ(pages[1].at("gridPath"), "full");
    EXPECT_EQ(pages[1].at("gridFallback"), "adaptiveEvidence");
    EXPECT_EQ(pages[1].at("textSource"), "none");
    EXPECT_EQ(pages[2].at("gridFallback"), "adaptiveEvidence");
    EXPECT_EQ(pages[2].at("gridMethod"), "fixed");
    EXPECT_EQ(pages[2].at("adaptiveEvaluated"), true);
    EXPECT_NE(pages[3].at("rotationDegrees"), 0);
    EXPECT_GT(pages[3].at("alignedSize").at("width").get<int>(), 1500);
    for (const std::string stage :
         {"06_detected_lines.pdf", "07_repaired_lines.pdf", "08_detected_tables.pdf",
          "09_table_rows.pdf", "10_table_columns.pdf", "11_table_cells.pdf"}) {
        SCOPED_TRACE(stage);
        const auto doc = pdf::open_document(run / stage);
        ASSERT_EQ(doc->pages(), 4);
        for (int i = 0; i < doc->pages(); ++i) {
            SCOPED_TRACE(i);
            auto page = pdf::load_page(*doc, i);
            const auto bytes = page->text().to_utf8();
            const std::string label(bytes.begin(), bytes.end());
            EXPECT_THAT(label, testing::HasSubstr("Page " + std::to_string(i + 1)));
            EXPECT_THAT(label, testing::HasSubstr(i == 1 ? "selected adaptive" : "selected fixed"));
            if (!i) {
                EXPECT_THAT(label, testing::HasSubstr("rejected"));
            }
            const pdf::Renderer renderer;
            auto image = renderer.render(*page, 300, "Cannot render geometry");
            const auto pixels = pdf::pixel_view(image);
            if (i == 0 && stage == "06_detected_lines.pdf") {
                const auto p = pixels.at<cv::Vec3b>(100, 300);
                EXPECT_GT(p[2], p[0] + 80);
            }
            if (i == 1 || i == 2) {
                const auto a = pixels.at<cv::Vec3b>(160, 220);
                const auto b = pixels.at<cv::Vec3b>(160, 580);
                const auto c = pixels.at<cv::Vec3b>(340, 220);
                if (stage == "06_detected_lines.pdf" || stage == "07_repaired_lines.pdf") {
                    const auto vertical = pixels.at<cv::Vec3b>(160, 400);
                    EXPECT_GT(vertical[0], vertical[2] + 80);
                    // The pale extra line is in both source images but only the adaptive mask.
                    const auto extra = pixels.at<cv::Vec3b>(30, 240);
                    if (i == 1) {
                        EXPECT_GT(std::abs(extra[0] - extra[2]), 60);
                    } else {
                        EXPECT_NEAR(extra[0], 205, 15);
                        EXPECT_EQ(extra[0], extra[2]);
                    }
                } else {
                    EXPECT_NE(a[0], a[2]);
                    EXPECT_EQ(a == b,
                              stage == "08_detected_tables.pdf" || stage == "09_table_rows.pdf");
                    EXPECT_EQ(a == c,
                              stage == "08_detected_tables.pdf" || stage == "10_table_columns.pdf");
                    if (stage == "08_detected_tables.pdf") {
                        EXPECT_THAT(label, testing::HasSubstr("2 rows"));
                        EXPECT_THAT(label, testing::HasSubstr("2 columns"));
                        EXPECT_THAT(label, testing::HasSubstr("4 cells"));
                        EXPECT_THAT(label, testing::HasSubstr("strong"));
                    }
                }
            }
            if (i == 3) {
                EXPECT_GT(page->page_rect().width(), 360);
                // The center rule must follow the deskewed image, not the original slant.
                auto deskew = pdf::open_document(run / "05_deskew.pdf");
                auto aligned = pdf::load_page(*deskew, i);
                auto reference = renderer.render(*aligned, 300, "Cannot render aligned page");
                const auto mask = pdf::pixel_view(reference);
                ASSERT_EQ(mask.cols, pixels.cols);
                if (stage == "06_detected_lines.pdf" || stage == "07_repaired_lines.pdf") {
                    for (int y : {270, 730}) {
                        const auto search = mask(cv::Rect(600, y, 300, 1));
                        cv::Mat gray;
                        cv::cvtColor(search, gray, cv::COLOR_BGR2GRAY);
                        std::vector<cv::Point> ink;
                        cv::findNonZero(gray < 100, ink);
                        ASSERT_FALSE(ink.empty());
                        const auto p = pixels.at<cv::Vec3b>(y, 600 + ink[ink.size() / 2].x);
                        EXPECT_GT(p[0], p[2] + 80);
                    }
                }
            }
        }
    }
    for (const std::string stage :
         {"01_grayscale.pdf", "01a_detected_artifacts.pdf", "01b_artifact_mask.pdf",
          "01c_corrected_grayscale.pdf", "02_binary.pdf", "03_adaptive_binary.pdf",
          "04_denoised.pdf", "05_deskew.pdf"}) {
        SCOPED_TRACE(stage);
        const auto doc = pdf::open_document(run / stage);
        ASSERT_EQ(doc->pages(), 4);
        for (int i = 0; i < doc->pages(); ++i) {
            SCOPED_TRACE(i);
            auto page = pdf::load_page(*doc, i);
            const auto bytes = page->text().to_utf8();
            const std::string label(bytes.begin(), bytes.end());
            EXPECT_THAT(label, testing::HasSubstr("Page " + std::to_string(i + 1)));
            const auto box = page->page_rect();
            if (i == 3 && stage == "05_deskew.pdf") {
                EXPECT_GT(box.width(), 360);
                EXPECT_GT(box.height(), 240 + 16);
                EXPECT_THAT(label, testing::HasSubstr("degrees"));
            } else {
                EXPECT_NEAR(box.width(), i == 0 ? 144 : i == 3 ? 360 : 192, 0.25);
                EXPECT_NEAR(box.height(), (i == 0 ? 120 : i == 3 ? 240 : 115.2) + 16, 0.25);
                if (stage == "05_deskew.pdf") {
                    EXPECT_THAT(label, testing::HasSubstr("no rotation"));
                }
            }
            if (stage == "03_adaptive_binary.pdf") {
                if (i == 0) {
                    EXPECT_THAT(label, testing::HasSubstr("skipped"));
                }
                if (i == 1) {
                    EXPECT_THAT(label, testing::HasSubstr("selected adaptive"));
                }
                if (i == 2) {
                    EXPECT_THAT(label, testing::HasSubstr("selected fixed"));
                }
            }
            if (i != 1 && i != 2) continue;
            const pdf::Renderer renderer;
            auto image = renderer.render(*page, 300, "Cannot render diagnostic");
            const auto raster = pdf::pixel_view(image);
            // The pale grid is missing from fixed, but present in the selected images.
            const auto rule = cv::mean(raster(cv::Rect(399, 110, 3, 60)))[0];
            if (stage == "01b_artifact_mask.pdf") {
                EXPECT_EQ(rule, 0);
                EXPECT_TRUE(pages[i].at("scanArtifacts").empty());
            } else if (i == 1 &&
                       (stage == "01_grayscale.pdf" || stage == "01a_detected_artifacts.pdf" ||
                        stage == "01c_corrected_grayscale.pdf"))
                EXPECT_NEAR(rule, 205, 10);
            else if (i == 1 && stage == "02_binary.pdf")
                EXPECT_GT(rule, 245);
            else
                EXPECT_LT(rule, 50);
            if (stage == "02_binary.pdf") {
                EXPECT_LT(raster.at<cv::Vec3b>(20, 20)[0], 180);
            }
            if (stage == "04_denoised.pdf") {
                EXPECT_GT(raster.at<cv::Vec3b>(20, 20)[0], 245);
            }
        }
    }
}

TEST(ProcessPdfDebug, MarksOnlyTheOriginalStripeAndKeepsTheOrdinaryResult) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    pdf::Surface surface(cairo_pdf_surface_create("stripe.pdf", 240, 216), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_source_rgb(cr, 0.78, 0.78, 0.78);
    cairo_rectangle(cr, 96, 0, 1.92, 216);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_rectangle(cr, 30, 48, 180, 120);
    cairo_move_to(cr, 120, 48);
    cairo_line_to(cr, 120, 168);
    cairo_stroke(cr);
    cairo_move_to(cr, 60, 100);
    cairo_show_text(cr, "ABC");
    cairo_show_page(cr);
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));

    const auto plain = process_pdf::process_pdf("stripe.pdf", 1);
    ASSERT_FALSE(plain.at(0).tables.empty());
    std::ostringstream bytes;
    process_pdf::write_result(bytes, plain);
    debug::trace_pdf("stripe.pdf");
    const fs::path run = "output/debug/stripe";
    EXPECT_EQ(read_bytes(run / "20_result.json"), bytes.str());
    const auto pages = nlohmann::json::parse(read_bytes(run / "report.json")).at("pages");
    EXPECT_TRUE(pages.at(1).at("scanArtifacts").empty());
    const auto& bands = pages.at(0).at("scanArtifacts");
    ASSERT_EQ(bands.size(), 1u);
    const auto& band = bands.at(0);
    EXPECT_EQ(band.at("orientation"), "vertical");
    EXPECT_EQ(band.at("bounds").at("x"), 400);
    EXPECT_EQ(band.at("width"), 8);
    EXPECT_EQ(band.at("background"), 255);
    EXPECT_NEAR(band.at("strength").get<int>(), 56, 1);
    EXPECT_EQ(band.at("spans").at(0), band.at("bounds"));
    for (const std::string stage : {"01_grayscale.pdf", "01a_detected_artifacts.pdf",
                                    "01b_artifact_mask.pdf", "01c_corrected_grayscale.pdf"}) {
        SCOPED_TRACE(stage);
        const auto doc = pdf::open_document(run / stage);
        const auto view = pdf::load_page(*doc, 0);
        auto image = pdf::Renderer().render(*view, 300, "Cannot render stripe");
        const auto pixels = pdf::pixel_view(image);
        const auto stripe = pixels.at<cv::Vec3b>(320, 404);
        const auto rule = pixels.at<cv::Vec3b>(320, 500);
        if (stage == "01a_detected_artifacts.pdf") {
            EXPECT_GT(stripe[2], stripe[0] + 70);
            EXPECT_EQ(rule[2], rule[0]);
        } else if (stage == "01b_artifact_mask.pdf") {
            EXPECT_GT(stripe[0], 245);
            EXPECT_LT(rule[0], 10);
            EXPECT_LT(pixels.at<cv::Vec3b>(320, 390)[0], 10);
        } else {
            EXPECT_NEAR(stripe[0], stage == "01_grayscale.pdf" ? 199 : 255, 2);
            EXPECT_LT(rule[0], 10);
            EXPECT_LT(pixels.at<cv::Vec3b>(200, 404)[0], 10);
        }
    }
}

TEST(ProcessPdfDebug, LightGridCanUseOnlyOcrWithoutRunningSkippedGeometry) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    pdf::Surface surface(cairo_pdf_surface_create("clean.pdf", 480, 540), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_rectangle(cr, 20, 40, 320, 100);
    cairo_move_to(cr, 180, 40);
    cairo_line_to(cr, 180, 140);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, 45, 98);
    cairo_text_path(cr, "12345");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));

    const auto plain = process_pdf::process_pdf("clean.pdf", 1);
    EXPECT_EQ(plain.at(0).tables.at(0), (tables_to_json::Table{{"12345", ""}}));
    std::ostringstream bytes;
    process_pdf::write_result(bytes, plain);
    debug::trace_pdf("clean.pdf");
    const fs::path run = "output/debug/clean";
    EXPECT_EQ(read_bytes(run / "20_result.json"), bytes.str());
    const auto report = nlohmann::json::parse(read_bytes(run / "report.json"));
    EXPECT_EQ(report.at("textSourcePages").at("ocr"), 1);
    EXPECT_EQ(report.at("lightPages"), 1);
    EXPECT_EQ(report.at("fallbackPages"), 0);
    const auto& page = report.at("pages").at(0);
    EXPECT_EQ(page.at("gridPath"), "light");
    EXPECT_EQ(page.at("gridFallback"), nullptr);
    EXPECT_EQ(page.at("textSource"), "ocr");
    EXPECT_EQ(page.at("acceptedOcrCells"), 1);
    EXPECT_EQ(page.at("mappedWords"), 0);
    EXPECT_FALSE(page.contains("stageMs"));
    for (auto file : {"03_adaptive_binary.pdf", "04_denoised.pdf", "05_deskew.pdf"}) {
        SCOPED_TRACE(file);
        const auto doc = pdf::open_document(run / file);
        const auto view = pdf::load_page(*doc, 0);
        const auto text = view->text().to_utf8();
        EXPECT_THAT(std::string(text.begin(), text.end()), testing::HasSubstr("skipped"));
    }
}

TEST(ProcessPdfDebug, ReportJoinsSortedAndOmittedGroupsWithoutInventingLogicalRanges) {
    using namespace parsing;
    using namespace parsing::tables_to_json;
    test_support::WorkingDirectory directory;
    // T1's narrow box collapses under export edge clustering. T2 and T3 come
    // from groups 3 and 0, and T2's original cell order is right to left.
    Grid grid{{{{12, 72, 60, 30}, {}, {}}},
              {},
              {{{10, 5, 1, 10}, {}, {}}},
              {{{60, 22, 40, 30}, {}, {{64, 30, 80, 38, "right"}}},
               {{20, 22, 40, 30}, {}, {{24, 39, 38, 45, "002"}, {24, 25, 38, 30, "АБ"}}}}};
    debug::CellTraces traces;
    for (const auto& group : grid)
        for (const auto& cell : group) traces[&cell].outcome = debug::Outcome::empty_layout;
    auto& left = traces.at(&grid[3][1]);
    left.outcome = debug::Outcome::accepted;
    left.native_rejected = true;
    left.chosen = 0;
    text_layer_pdf::Candidate candidate{
        tesseract::PSM_SINGLE_BLOCK, text_layer_pdf::Preparation::Cleaned, {}, "АБ 002"};
    candidate.score = 37;
    left.attempts.emplace_back(candidate, cv::Point{}, debug::RetryReason::none);
    debug::PageInfo info{{500, 500}, true, false, false, true, 0, {}};
    info.confidence.resize(grid.size());
    info.confidence[3] = Confidence::strong;
    const auto ordinary = export_grid(grid);
    ExportMap mapping;
    auto tables = export_grid(grid, mapping);
    ASSERT_EQ(tables, ordinary);
    ASSERT_EQ(tables.size(), 2u);
    debug::Report writer(".");
    writer.capture(info, grid, traces, mapping, tables);
    process_pdf::PageMetrics metrics;
    metrics.detected_cells = 4;
    metrics.skipped_empty = 3;
    metrics.ocr_calls = 1;
    const process_pdf::PageResult result{true, tables, {}};
    writer.append(result, metrics);
    writer.publish("dir/fixture.pdf", {result});
    const auto report = nlohmann::json::parse(read_bytes("report.json"));
    EXPECT_EQ(report.at("input"), "fixture.pdf");
    const auto& groups = report.at("pages").at(0).at("tables");
    ASSERT_EQ(groups.size(), 3u);
    EXPECT_EQ(groups[0].at("exportIndex"), nullptr);
    EXPECT_EQ(groups[0].at("cells").at(0).at("finalText"), nullptr);
    EXPECT_EQ(groups[1].at("exportIndex"), 0);
    EXPECT_EQ(groups[1].at("structure"), "strong");
    EXPECT_EQ(groups[1].at("columns"), nullptr);
    EXPECT_EQ(groups[2].at("exportIndex"), 1);
    EXPECT_EQ(groups[2].at("cells").at(0).at("finalText"), "");
    const auto& cell = groups[1].at("cells").at(0);
    EXPECT_EQ(cell.at("id"), "P1");
    EXPECT_EQ(cell.at("row"), nullptr);
    EXPECT_EQ(cell.at("column"), nullptr);
    EXPECT_EQ(cell.at("rowspan"), nullptr);
    EXPECT_EQ(cell.at("nativeRejected"), true);
    EXPECT_EQ(cell.at("finalText"), "АБ\n002");
    EXPECT_EQ(cell.at("attempts").at(0).at("rawText"), "АБ 002");
    EXPECT_EQ(cell.at("attempts").at(0).at("displayConfidence"), nullptr);
    EXPECT_EQ(cell.at("attempts").at(0).at("score"), 37);
}

TEST(ProcessPdfDebug, LateReportConflictPreservesFinalPdfButDoesNotPublishResult) {
    test_support::WorkingDirectory directory;
    {
        parsing::debug::Report report(".");
        parsing::debug::StagePdf final("19_final_result.pdf");
        final.skipped({250, 250}, "Page 1 - no exported tables");
        report.capture({{250, 250}, false, false, false, false, 0, {}}, {}, {}, {}, {});
        report.append({}, {});
        final.publish(1);
        fs::create_symlink("missing", "report.json");
        EXPECT_THROW(report.publish("demo.pdf", {{}}), fs::filesystem_error);
    }
    EXPECT_EQ(fs::read_symlink("report.json"), "missing");
    EXPECT_EQ(parsing::pdf::open_document("19_final_result.pdf")->pages(), 1);
    EXPECT_FALSE(fs::exists("20_result.json"));
    EXPECT_EQ(std::distance(fs::directory_iterator("."), fs::directory_iterator()), 2);
    fs::remove("report.json");
    fs::create_symlink("missing", "20_result.json");
    EXPECT_THROW(parsing::debug::Report("."), std::runtime_error);
    EXPECT_EQ(fs::read_symlink("20_result.json"), "missing");
    EXPECT_EQ(std::distance(fs::directory_iterator("."), fs::directory_iterator()), 2);
}

TEST(ProcessPdfDebug, FinalResultConflictLeavesFinishedReportAndDoesNotOverwrite) {
    test_support::WorkingDirectory directory;
    {
        parsing::debug::Report report(".");
        report.capture({{250, 250}, false, false, false, false, 0, {}}, {}, {}, {}, {});
        report.append({}, {});
        EXPECT_FALSE(fs::exists("report.json"));
        fs::create_symlink("missing", "20_result.json");
        EXPECT_THROW(report.publish("demo.pdf", {{}}), fs::filesystem_error);
    }
    const auto report = nlohmann::json::parse(read_bytes("report.json"));
    EXPECT_EQ(report.at("pages").at(0).at("status"), "rejected");
    EXPECT_EQ(fs::read_symlink("20_result.json"), "missing");
    EXPECT_EQ(std::distance(fs::directory_iterator("."), fs::directory_iterator()), 2);
}

TEST(ProcessPdfDebug, LatePublicationConflictKeepsCompletedPdfAndSymlink) {
    test_support::WorkingDirectory directory;
    {
        parsing::debug::StagePdf first("first.pdf"), next("next.pdf");
        const cv::Mat image(80, 120, CV_8U, cv::Scalar(255));
        first.append(image, "Page 1");
        next.append(image, "Page 1");
        first.publish();
        fs::create_symlink("missing", "next.pdf");
        EXPECT_THROW(next.publish(), fs::filesystem_error);
    }
    EXPECT_EQ(parsing::pdf::open_document("first.pdf")->pages(), 1);
    EXPECT_EQ(fs::read_symlink("next.pdf"), "missing");
    EXPECT_FALSE(fs::exists("missing"));
    EXPECT_EQ(std::distance(fs::directory_iterator("."), fs::directory_iterator()), 2);
}

TEST(ProcessPdfDebug, PublishesStagesPreflightsConflictsAndRegeneratesTable) {
    test_support::WorkingDirectory directory;
    const fs::path input = "scan with spaces;test.pdf";
    ASSERT_NO_THROW(test_support::create_pdf_fixture(input, true));
    process_pdf_debug(input, PARSING_TEST_BINARY_DIR);
    for (const auto* folder : {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs",
                               "output/detect_tables_docs", "output/text_layer_docs"}) {
        SCOPED_TRACE(folder);
        std::unique_ptr<poppler::document> document(
            poppler::document::load_from_file((fs::path(folder) / input).string()));
        ASSERT_NE(document, nullptr);
        EXPECT_EQ(document->pages(), 1);
    }
    for (const auto* folder : {"contrast_docs", "denoise_docs", "rotated_docs",
                               "detect_tables_docs", "text_layer_docs", "json_docs"}) {
        EXPECT_FALSE(fs::exists(folder)) << folder;
    }
    fs::path json_name = input;
    json_name.replace_extension(".json");
    const auto expected = nlohmann::json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
    EXPECT_EQ(nlohmann::json::parse(read_bytes(fs::path("output/json_docs") / json_name)),
              expected);
    for (const auto* folder : {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs",
                               "output/detect_tables_docs", "output/text_layer_docs"})
        ASSERT_TRUE(fs::remove(fs::path(folder) / input));
    EXPECT_THROW(process_pdf_debug(input, PARSING_TEST_BINARY_DIR), std::exception);
    EXPECT_FALSE(fs::exists(fs::path("output/contrast_docs") / input))
        << "All output conflicts must be checked before the first stage";
    ASSERT_TRUE(fs::remove(fs::path("output/json_docs") / json_name));
    process_pdf_debug(input, PARSING_TEST_BINARY_DIR);
    EXPECT_EQ(nlohmann::json::parse(read_bytes(fs::path("output/json_docs") / json_name)),
              expected);
}

TEST(ProcessPdfDebug, FailedStageRaisesError) {
    test_support::WorkingDirectory directory;
    EXPECT_THROW(run_stage("/bin/false", "scan with spaces;test.pdf"), std::exception);
}

TEST(ProcessPdfDebug, NoTablesSkipsDownstreamStages) {
    test_support::WorkingDirectory directory;
    const fs::path blank = "blank.pdf";
    ASSERT_NO_THROW(test_support::create_pdf_fixture(blank, false));
    process_pdf_debug(blank, PARSING_TEST_BINARY_DIR);
    EXPECT_TRUE(fs::is_regular_file(fs::path("output/rotated_docs") / blank));
    EXPECT_FALSE(fs::exists(fs::path("output/detect_tables_docs") / blank));
    EXPECT_FALSE(fs::exists(fs::path("output/text_layer_docs") / blank));
    EXPECT_FALSE(fs::exists("output/json_docs/blank.json"));
}
} // namespace
