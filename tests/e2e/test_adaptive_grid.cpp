#include "tables/pdf_filter_table_pages.h"
#include "pdf/raster_writer.h"
#include "pipeline/pdf_extract_tables.h"
#include "pipeline/grid_selection.h"
#include "debug/page_trace.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>

TEST(AdaptiveGrid, KeepsClosedCellsWithoutPromotingBackgroundsOrPaleFrames) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    pdf::Surface surface(cairo_pdf_surface_create("shades.pdf", 192, 115.2), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    for (int kind = 0; kind < 6; ++kind) {
        cv::Mat paper(480, 800, CV_8U, cv::Scalar(255));
        for (int x = 0; x < paper.cols; ++x) {
            if (kind == 1) paper.col(x).setTo(165);
            if (kind == 2) paper.col(x).setTo(140 + x / 7);
            if (kind == 3) paper.col(x).setTo(255 - 120 * std::exp(-std::pow((x - 330) / 130., 2)));
            if (kind == 4) paper.col(x).setTo(211);
        }
        if (kind == 5) cv::RNG(33).fill(paper, cv::RNG::NORMAL, 245, 6);
        auto append = [&](const cv::Mat& image) {
            pdf::append_page(surface.get(), context.get(), image, 192, 115.2);
        };
        append(paper);
        cv::Mat rules = cv::Mat::zeros(paper.size(), CV_8U);
        cv::rectangle(rules, {80, 60}, {720, 420}, 255, 2);
        const int contrast = kind == 4 ? 23 : kind == 5 ? 245 : 40;
        cv::Mat frame = paper.clone();
        cv::subtract(paper, contrast, frame, rules);
        if (kind == 0) append(frame);
        cv::line(rules, {80, 240}, {720, 240}, 255, 2);
        cv::line(rules, {400, 60}, {400, 420}, 255, 2);
        cv::subtract(paper, contrast, frame, rules);
        append(frame);
    }
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
    const auto pages = process_pdf::process_pdf("shades.pdf", 2);
    ASSERT_EQ(pages.size(), 13u);
    for (size_t i = 0; i < pages.size(); ++i) {
        SCOPED_TRACE(i);
        if (i < 2 || i % 2) {
            EXPECT_FALSE(pages[i].kept);
            continue;
        }
        ASSERT_EQ(pages[i].tables.size(), 1u);
        EXPECT_EQ(pages[i].tables.front(), (tables_to_json::Table{{"", ""}, {"", ""}}));
    }
}

TEST(AdaptiveGrid, ChecksBothTablesAndFallsBackOnUnexplainedInk) {
    using namespace parsing;
    using namespace process_pdf::detail;
    enum Kind { clean, pale, broken, loose, shadow, skew, partial, speck, orphan };
    for (auto kind : {clean, pale, broken, loose, shadow, skew, partial, speck, orphan}) {
        SCOPED_TRACE(kind);
        cv::Mat gray(600, 1200, CV_8U, cv::Scalar(255));
        cv::rectangle(gray, {60, 80}, {540, 500}, 0, 3);
        cv::line(gray, {300, 80}, {300, 500}, 0, 3);
        const int shade = kind == pale ? 210 : 0;
        cv::rectangle(gray, {660, 100}, {1140, 500}, shade, 3);
        cv::line(gray, {900, 100}, {900, 500}, shade, 3);
        cv::line(gray, {660, 300}, {1140, 300}, shade, 3);
        if (kind == broken) gray(cv::Rect(770, 95, 5, 11)).setTo(255);
        if (kind == partial) gray(cv::Rect(770, 95, 90, 11)).setTo(255);
        if (kind == loose) cv::line(gray, {600, 30}, {600, 570}, 205, 2);
        if (kind == shadow)
            for (int x = 0; x < gray.cols; ++x) cv::min(gray.col(x), 210 + x / 30, gray.col(x));
        if (kind == skew) gray = rotate_pdf::rotate_image(gray, 0.1);
        if (kind == speck) gray.at<uchar>(10, 10) = 0;
        // Short enough to pass the glyph probe, but detected as an open component.
        if (kind == orphan) cv::line(gray, {550, 40}, {580, 40}, 0, 5);
        const auto source = gray.clone();
        const auto full = select_grid(gray, nullptr, GridPolicy::full);
        debug::GridTrace trace;
        const auto chosen = select_grid(gray, &trace, GridPolicy::try_light);
        EXPECT_EQ(chosen.decision.lightweight, kind == clean);
        EXPECT_EQ(chosen.decision.fallback.empty(), kind == clean);
        if (kind == orphan) {
            EXPECT_TRUE(chosen.decision.fallback == "unsupportedGrid" ||
                        chosen.decision.fallback == "inclinedLine");
            EXPECT_TRUE(
                trace.fixed.confidence.empty()); // No evidence leaked from the rejected grid.
        }
        if (kind == pale) {
            EXPECT_EQ(chosen.decision.fallback, "adaptiveEvidence");
        }
        EXPECT_EQ(cv::norm(source, gray, cv::NORM_INF), 0);
        ASSERT_TRUE(chosen.kept);
        EXPECT_EQ(chosen.kept, full.kept);
        EXPECT_EQ(chosen.adaptive, full.adaptive);
        EXPECT_EQ(chosen.transform.has_value(), full.transform.has_value());
        EXPECT_EQ(cv::norm(chosen.binary, full.binary, cv::NORM_INF), 0);
        EXPECT_EQ(cv::norm(chosen.mask, full.mask, cv::NORM_INF), 0);
        const auto tables = tables_to_json::export_grid(chosen.grid);
        EXPECT_EQ(tables, tables_to_json::export_grid(full.grid));
        if (kind == clean || kind == pale || kind == broken) {
            EXPECT_EQ(tables,
                      (std::vector<tables_to_json::Table>{{{"", ""}}, {{"", ""}, {"", ""}}}));
        }
        if (kind == clean) {
            EXPECT_FALSE(trace.adaptive);
            EXPECT_EQ(std::count(trace.fixed.confidence.begin(), trace.fixed.confidence.end(),
                                 tables_to_json::Confidence::strong),
                      2);
        }
        if (kind == pale) {
            ASSERT_TRUE(trace.adaptive);
            EXPECT_TRUE(chosen.adaptive);
            EXPECT_EQ(trace.fixed.binary.at<uchar>(200, 900), 255);
            EXPECT_EQ(trace.adaptive->binary.at<uchar>(200, 900), 0);
        }
        if (kind == speck) {
            EXPECT_EQ(trace.fixed.binary.at<uchar>(10, 10), 0);
            EXPECT_EQ(trace.fixed.denoised.at<uchar>(10, 10), 255);
        }
    }
}

TEST(AdaptiveGrid, TallGlyphsGoStraightToFullSelectionOnShortPages) {
    using namespace parsing::process_pdf::detail;
    cv::Mat gray(1000, 1500, CV_8U, cv::Scalar(255));
    cv::rectangle(gray, {80, 80}, {1420, 920}, 0, 4);
    cv::line(gray, {750, 80}, {750, 920}, 0, 4);
    // A tall stem can pass the vertical rule cutoff despite being a compact mark.
    cv::line(gray, {220, 200}, {224, 250}, 0, 5);
    const auto full = select_grid(gray, nullptr, GridPolicy::full);
    const auto chosen = select_grid(gray);
    EXPECT_EQ(chosen.decision.fallback, "tallMark");
    ASSERT_TRUE(chosen.kept);
    ASSERT_TRUE(full.kept);
    EXPECT_EQ(chosen.largest_group(), 2u);
    EXPECT_EQ(cv::norm(chosen.mask, full.mask, cv::NORM_INF), 0);
    EXPECT_EQ(cv::norm(chosen.binary, full.binary, cv::NORM_INF), 0);
}

TEST(DamagedGrid, RecoversOnlyConnectedCellsAfterPageRejection) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    pdf::Surface surface(cairo_pdf_surface_create("broken.pdf", 192, 115.2), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    for (int gap : {5, 40}) {
        cv::Mat image(480, 800, CV_8UC3, cv::Scalar::all(255));
        cv::rectangle(image, {80, 60}, {720, 420}, {}, 2);
        cv::line(image, {400, 60}, {400, 420}, {}, 2);
        for (int x : {210, 550}) image(cv::Rect(x, 55, gap, 10)).setTo(cv::Scalar::all(255));
        EXPECT_FALSE(detect_tables_pdf::has_table(image));
        pdf::append_page(surface.get(), context.get(), image, 192, 115.2);
    }
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
    const auto pages = process_pdf::process_pdf("broken.pdf", 2);
    ASSERT_EQ(pages.size(), 2u);
    EXPECT_EQ(pages[0].tables, (std::vector<tables_to_json::Table>{{{"", ""}}}));
    EXPECT_FALSE(pages[1].kept);
}

TEST(StructureCorpus, PageSelectionIncludesAmbiguousFrames) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    pdf::Surface surface(cairo_pdf_surface_create("structure.pdf", 192, 115.2),
                         cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    enum Kind {
        grid,
        row,
        column,
        merged,
        damaged,
        neighbors,
        single,
        border,
        title,
        stamp,
        nested,
        blank,
        cross
    };
    for (auto kind : {grid, row, column, merged, damaged, neighbors, single, border, title, stamp,
                      nested, blank, cross}) {
        cv::Mat image(480, 800, CV_8U, cv::Scalar(255));
        auto box = [&](int x, int y, int r, int b) { cv::rectangle(image, {x, y}, {r, b}, 0, 2); };
        if (kind <= damaged || kind == single || kind == nested) box(80, 60, 720, 420);
        if (kind <= damaged && kind != row) cv::line(image, {80, 160}, {720, 160}, 0, 2);
        if (kind <= damaged && kind != column)
            cv::line(image, {300, kind == merged ? 160 : 60}, {300, 420}, 0, 2);
        if (kind == damaged) image(cv::Rect(490, 55, 60, 10)).setTo(255);
        if (kind == neighbors)
            for (int x : {60, 440}) {
                box(x, 60, x + 300, 420);
                cv::line(image, {x + 130, 60}, {x + 130, 420}, 0, 2);
            }
        if (kind == border || kind == nested) box(4, 4, 795, 475);
        if (kind == title) {
            box(100, 30, 700, 110);
            cv::putText(image, "TITLE", {330, 85}, cv::FONT_HERSHEY_SIMPLEX, 1, 0, 2);
        }
        if (kind == stamp) {
            box(510, 330, 760, 450);
            cv::line(image, {510, 390}, {760, 390}, 0, 2);
            cv::line(image, {600, 390}, {600, 450}, 0, 2);
        }
        if (kind == cross) {
            cv::line(image, {80, 160}, {720, 160}, 0, 2);
            cv::line(image, {300, 60}, {300, 420}, 0, 2);
        }
        pdf::append_page(surface.get(), context.get(), image, 192, 115.2);
    }
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
    std::vector<process_pdf::PageMetrics> metrics;
    const auto pages = process_pdf::measure_pdf("structure.pdf", 2, metrics);
    using tables_to_json::Confidence;
    ASSERT_EQ(metrics.size(), 13u);
    for (size_t i = 0; i <= nested; ++i) {
        SCOPED_TRACE(i);
        const auto& components = metrics[i].components;
        ASSERT_FALSE(components.empty());
        const auto best = std::max_element(
            components.begin(), components.end(),
            [](const auto& a, const auto& b) { return a.confidence < b.confidence; });
        // A ruled stamp is structurally indistinguishable from a merged table.
        if (i <= neighbors || i == stamp)
            EXPECT_EQ(best->confidence, Confidence::strong);
        else if (i == border)
            EXPECT_EQ(best->confidence, Confidence::unlikely);
        else
            EXPECT_EQ(best->confidence, Confidence::ambiguous);
    }
    ASSERT_EQ(pages.size(), 13u);
    size_t tp = 0, fp = 0, fn = 0;
    for (size_t i = 0; i < pages.size(); ++i) {
        SCOPED_TRACE(i);
        const bool positive = i <= neighbors;
        if (pages[i].kept)
            ++(positive ? tp : fp);
        else if (positive)
            ++fn;
        // These five negative labels document current false positives, not desired tables.
        const bool known_false_positive =
            i == single || i == border || i == title || i == stamp || i == nested;
        EXPECT_EQ(pages[i].kept, positive || known_false_positive);
    }
    EXPECT_EQ(tp, 6u);
    EXPECT_EQ(fp, 5u);
    EXPECT_EQ(fn, 0u);
}

TEST(LogicalGrid, RepairedDividerBelowHeaderAndSeparateTable) {
    using namespace parsing::tables_to_json;
    cv::Mat image(480, 1000, CV_8UC3, cv::Scalar::all(255));
    cv::rectangle(image, {40, 40}, {640, 420}, {}, 4);
    cv::line(image, {40, 140}, {640, 140}, {}, 2);
    cv::line(image, {180, 140}, {180, 420}, {}, 2);
    image(cv::Rect(175, 215, 11, 5)).setTo(cv::Scalar::all(255));
    cv::rectangle(image, {700, 60}, {940, 400}, {}, 2);
    const auto lines = line_detection::detect(image, {0.02, true});
    auto mask = line_detection::rasterize(lines, image.size());
    const auto groups = reconstruct_grid(image, lines, mask, render_dpi);
    size_t count = 0;
    for (const auto& group : groups) {
        for (const auto& cell : group) {
            ++count;
            ASSERT_TRUE(cell.range);
            const auto& r = *cell.range;
            const bool adjacent = cell.interior.x > 650;
            const bool header = !adjacent && cell.interior.y < 100;
            EXPECT_EQ(group.size(), adjacent ? 1u : 3u);
            EXPECT_EQ(r.column, !adjacent && cell.interior.x > 100 ? 1u : 0u);
            EXPECT_EQ(r.row, adjacent || header ? 0u : 1u);
            EXPECT_EQ(r.colspan, header ? 2u : 1u);
            EXPECT_EQ(r.rowspan, 1u);
            EXPECT_TRUE(cell.ocr_bounds.empty());
        }
    }
    EXPECT_EQ(count, 4u);
}
