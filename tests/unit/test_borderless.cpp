#include "tables/borderless.h"
#include <gtest/gtest.h>
#include <algorithm>

namespace {
using namespace parsing::tables_to_json;
using experimental::borderless;

std::vector<Word> sample() {
    std::vector<Word> words;
    for (int i = 0; i < 3; ++i) {
        double y = 20.0 * i;
        words.push_back({10, y, 35, y + 10, "Part"});
        words.push_back({38, y + 1, 45, y + 11, "A"});
        words.push_back({100. - 8 * i, y, 110. + 8 * i, y + 10, std::to_string(i + 1)});
        words.push_back({200. - 8 * i, y, 224. + 16 * i, y + 10,
                         std::string(i + 1, '1') + "," + std::string(2 * i + 1, '0')});
        words.push_back({320. - 6 * i, y, 340, y + 10, "0012"});
    }
    return words;
}

TEST(Borderless, UsesDistinctAnchorsAndKeepsOriginalValues) {
    auto words = sample();
    std::reverse(words.begin(), words.end());
    auto grid = borderless(words, {});
    ASSERT_EQ(grid.size(), 1u);
    ASSERT_EQ(grid.front().size(), 12u);
    const auto& cell = grid.front().back();
    ASSERT_TRUE(cell.range);
    EXPECT_EQ(cell.range->column, 3u);
    EXPECT_EQ(cell.range->row, 2u);
    EXPECT_TRUE(cell.interior.empty());
    const auto tables = export_grid(grid);
    ASSERT_EQ(tables.size(), 1u);
    ASSERT_EQ(tables.front().size(), 3u);
    EXPECT_EQ(tables.front().back(),
              (std::vector<std::string>{"Part A", "3", "111,00000", "0012"}));
}

TEST(Borderless, RejectsInconsistentSpacingOrAlignment) {
    auto words = sample();
    words[7].left += 15;
    words[7].right += 15;
    EXPECT_TRUE(borderless(words, {}).empty());
    words = sample();
    for (size_t i = 10; i < words.size(); ++i) {
        words[i].top += 8;
        words[i].bottom += 8;
    }
    EXPECT_TRUE(borderless(words, {}).empty());
}

TEST(Borderless, RequiresSharedWhitespaceAcrossRows) {
    auto words = sample();
    words[1].right = 89;
    EXPECT_TRUE(borderless(words, {}).empty());
}

TEST(Borderless, SuppressesOnlyOverlappingGroups) {
    auto words = sample(), next = words;
    for (auto& word : next) {
        word.top += 100;
        word.bottom += 100;
        words.push_back(word);
    }
    EXPECT_EQ(borderless(words, {}).size(), 2u);
    const auto result = borderless(words, {{{{20, 10, 120, 40}, {}, {}}}});
    ASSERT_EQ(result.size(), 2u);
    EXPECT_EQ(result.front().size(), 1u);
    ASSERT_FALSE(result.back().empty());
    EXPECT_EQ(result.back().front().bounds.y, 100);
}
} // namespace
