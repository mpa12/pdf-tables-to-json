#include "support/vector_grid.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <limits>

namespace {
using namespace test_support::vector_grid;
using namespace parsing::tables_to_json;

Page ruled() {
    return {{10, 20, 300, 240},
            0,
            {{Paint::stroke, {30, 240}, {270, 240}},
             {Paint::fill, {30, 179.5}, {270, 180.5}},
             {Paint::stroke, {30, 120}, {270, 120}},
             {Paint::stroke, {30, 60}, {270, 60}},
             {Paint::stroke, {30, 240}, {30, 60}},
             {Paint::fill, {149.5, 180}, {150.5, 60}},
             {Paint::stroke, {270, 240}, {270, 60}}}};
}

TEST(VectorGrid, SharedEdgesAndOverlappingFragmentsProduceOneRaggedTable) {
    auto page = ruled();
    page.objects.push_back({Paint::stroke, {150, 60}, {150, 120}});
    page.objects[0].b.x = 160;
    page.objects.push_back({Paint::stroke, {270, 240}, {159, 240}});
    auto grid = reconstruct(page);
    ASSERT_TRUE(grid);
    ASSERT_EQ(grid->size(), 1u);
    const auto& cells = grid->front();
    ASSERT_EQ(cells.size(), 5u);
    ASSERT_TRUE(cells.front().range);
    EXPECT_EQ(cells.front().range->colspan, 2u);
    EXPECT_EQ(cells.front().bounds, cv::Rect2d(20, 20, 240, 60));
    for (const auto& cell : cells) EXPECT_TRUE(cell.interior.empty());
    assign_words(*grid, {{190, 32, 215, 54, "Title"},
                         {55, 100, 75, 120, "001"},
                         {138, 155, 175, 173, "42"},
                         {20, 210, 80, 234, "outside"}});
    EXPECT_EQ(export_grid(std::move(*grid)),
              (std::vector<Table>{{{"Title"}, {"001", ""}, {"", "42"}}}));
}

TEST(VectorGrid, CropTransformAndQuarterTurnsKeepPhysicalSpans) {
    auto page = ruled();
    page.crop = {110, 30, 600, 240};
    for (auto& obj : page.objects) obj.transform = {2, 0, 90, 0, 1, 10};
    const cv::Rect2d header[] = {
        {40, 20, 480, 60}, {160, 40, 60, 480}, {80, 160, 480, 60}, {20, 80, 60, 480}};
    for (int i = 0; i < 4; ++i) {
        page.clockwise = i * 90;
        auto grid = reconstruct(page);
        ASSERT_TRUE(grid) << i;
        ASSERT_EQ(grid->size(), 1u);
        const auto& cells = grid->front();
        const auto span = std::find_if(cells.begin(), cells.end(),
                                       [&](const auto& c) { return c.bounds == header[i]; });
        ASSERT_NE(span, cells.end());
        ASSERT_TRUE(span->range);
        EXPECT_EQ(span->range->rowspan, i % 2 ? 2u : 1u);
        EXPECT_EQ(span->range->colspan, i % 2 ? 1u : 2u);
        if (i == 1) {
            assign_words(*grid, {{60, 80, 72, 96, "C"},
                                 {120, 80, 132, 96, "A"},
                                 {180, 400, 200, 425, "Title"},
                                 {60, 320, 72, 340, "D"},
                                 {120, 320, 132, 340, "B"}});
            EXPECT_EQ(export_grid(std::move(*grid)),
                      (std::vector<Table>{{{"C", "A", "Title"}, {"D", "B"}}}));
        }
    }
}

TEST(VectorGrid, DoesNotBridgeANarrowGapOrAcceptPartialOrNonrectangularFaces) {
    auto page = ruled();
    page.objects[0].b.x = 100;
    page.objects.push_back({Paint::stroke, {100.25, 240}, {270, 240}});
    EXPECT_FALSE(reconstruct(page));
    page.objects.back().a.x = 100;
    EXPECT_TRUE(reconstruct(page));
    page.objects[2].b.x = 150;
    page.objects[5].a.y = 120; // The open right and upper faces now form an L.
    EXPECT_FALSE(reconstruct(page));
    page = ruled();
    page.objects.erase(page.objects.begin() + 1, page.objects.begin() + 3);
    page.objects.erase(page.objects.begin() + 3); // Just the decorative frame.
    EXPECT_FALSE(reconstruct(page));
}

TEST(VectorGrid, RejectsWholePageInsteadOfDroppingUnexplainedObjects) {
    for (const auto paint :
         {Paint::hidden, Paint::clipped, Paint::image, Paint::fill, Paint::stroke}) {
        auto page = ruled();
        page.objects.push_back({paint, {40, 75}, {100, 210}});
        EXPECT_FALSE(reconstruct(page));
    }
    auto page = ruled();
    page.objects.push_back({Paint::stroke, {40, 75}, {100, 75}});
    EXPECT_FALSE(reconstruct(page));
    page = ruled();
    page.crop.x = 30; // Cuts half the left stroke.
    EXPECT_FALSE(reconstruct(page));
    page = ruled();
    page.objects[0].width = 3;
    EXPECT_FALSE(reconstruct(page));
    page = ruled();
    page.objects[1].transform(0, 1) = 0.1;
    EXPECT_FALSE(reconstruct(page));
    page = ruled();
    page.objects.back().b.y = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(reconstruct(page));
}
} // namespace
