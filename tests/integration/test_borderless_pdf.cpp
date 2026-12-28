#include "support/borderless_pdf.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <memory>

namespace {
using namespace parsing::tables_to_json;
using namespace test_support;

TEST(BorderlessPdf, RespectsReconstructedCellsAndLeavesStandaloneUnchanged) {
    WorkingDirectory directory;
    for (auto rules : {Rules::None, Rules::Full, Rules::Inner, Rules::Horizontal, Rules::Vertical,
                       Rules::Header}) {
        SCOPED_TRACE(static_cast<int>(rules));
        text_pdf("sample.pdf", amounts, rules);
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_file("sample.pdf"));
        ASSERT_TRUE(doc);
        std::unique_ptr<poppler::page> page(doc->create_page(0));
        ASSERT_TRUE(page);
        auto words = page_words(*page);
        ASSERT_FALSE(words.empty());
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_bgr24);
        auto rendered = renderer.render_page(page.get(), render_dpi, render_dpi);
        ASSERT_TRUE(rendered.is_valid());
        cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                      rendered.bytes_per_row());
        const auto lines = line_detection::detect(image, {0.02, true});
        auto mask = line_detection::rasterize(lines, image.size());
        auto grid = reconstruct_grid(image, lines, mask, render_dpi);
        assign_words(grid, words);
        auto combined = experimental::borderless(words, std::move(grid));
        EXPECT_EQ(export_grid(combined), std::vector<Table>{amounts});
        if (rules == Rules::Full) {
            // Contour indices include empty groups. Only one group has cells.
            for (const auto& group : combined)
                for (const auto& cell : group) EXPECT_FALSE(cell.interior.empty());
            EXPECT_EQ(extract_page(*page), std::vector<Table>{amounts});
        } else if (rules == Rules::None) {
            EXPECT_TRUE(extract_page(*page).empty());
        }
    }
}
} // namespace
