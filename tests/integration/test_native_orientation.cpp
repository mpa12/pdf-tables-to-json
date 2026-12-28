#include "pipeline/page_processing.h"
#include "tables/table_rotation.h"
#include "quality/orientation_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>

namespace {
using namespace parsing;
using namespace parsing::process_pdf::detail;
using namespace parsing::tables_to_json;
using nlohmann::json;

TEST(NativeOrientationPdf, InfersCorrectionsInTheRenderedFrameWithoutOcr) {
    test_support::WorkingDirectory directory;
    quality::write_orientation_fixture("sample");
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    for (bool scan : {false, true}) {
        SCOPED_TRACE(scan);
        DocumentReader doc(scan ? "sample/scan.pdf" : "sample/native.pdf");
        size_t decided = 0, abstained = 0;
        // Sample image-only pages at all turns, including metadata and mixed groups.
        for (int i = 0; i < doc.page_count(); ++i) {
            if (scan && i > 3 && i != 7 && i != 20) continue;
            SCOPED_TRACE(i + 1);
            auto gray = doc.grayscale(i);
            auto selection = select_grid(gray);
            ASSERT_TRUE(selection.kept);
            ASSERT_GT(selection.largest_group(), 0u);
            ExtractionStats stats;
            attach_pdf_words(selection, doc.words(i), stats);
            gray = selection.aligned_source(gray);
            erase_borders(selection, gray, nullptr, nullptr);
            auto& grid = selection.grid;
            std::vector<TableFrame> frames;
            size_t groups = 0;
            for (size_t g = 0; g < grid.size(); ++g) {
                if (grid[g].empty()) continue;
                ++groups;
                const auto result =
                    native_orientation(grid[g], gray, selection.binary, selection.adaptive);
                SCOPED_TRACE(result.reason);
                if (scan) {
                    EXPECT_FALSE(result.correction);
                    EXPECT_EQ(result.reason, "noNativeWords");
                    EXPECT_EQ(result.reliable_cells, 0u);
                    ++abstained;
                    continue;
                }
                cv::Rect2d bounds;
                for (const auto& cell : grid[g]) bounds |= cell.bounds;
                const auto label =
                    std::find_if(labels.begin(), labels.end(), [&](const json& entry) {
                        const auto& center = entry.at("center");
                        return entry.at("sourcePage") == i + 1 &&
                               bounds.contains({center[0], center[1]});
                    });
                ASSERT_NE(label, labels.end());
                if (!label->at("informative").get<bool>()) {
                    EXPECT_FALSE(result.correction);
                    EXPECT_EQ(result.reason, "insufficientSupport");
                    ++abstained;
                    continue;
                }
                ASSERT_TRUE(result.correction);
                EXPECT_EQ(static_cast<int>(*result.correction), label->at("correctionCW"));
                if (label->at("id") == "headers") {
                    EXPECT_EQ(result.votes[0], 8u);
                    EXPECT_EQ(result.votes[1], 1u);
                }
                ++decided;
                frames.push_back(rotate_table(grid, g, selection.binary, gray, *result.correction));
            }
            ASSERT_EQ(groups, i == 20 ? 2u : 1u);
            if (frames.empty()) continue;
            const auto tables = export_with_frames(grid, frames);
            ASSERT_EQ(tables.size(), groups);
            for (size_t t = 0; t < tables.size(); ++t)
                EXPECT_EQ(json(tables[t]), truth.at(i + t).at("table"));
        }
        EXPECT_EQ(decided, scan ? 0u : 18u);
        EXPECT_EQ(abstained, scan ? 7u : 4u);
    }
}
} // namespace
