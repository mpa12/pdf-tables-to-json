#include "quality/compare.h"
#include <gtest/gtest.h>

namespace {
using Json = nlohmann::json;
using quality::compare;

TEST(Quality, CountsUnicodeCodePointsAndKeepsNumericFormatting) {
    const auto ref = Json::parse(R"([{"page":1,"table":[["Я😀","001","-1 234,50","A1","", "Q"]]}])");
    const auto got = Json::parse(R"([{"page":1,"table":[["ё😀","01","-1 234,50","A1","X", ""]]}])");
    const auto report = compare(ref, got);
    EXPECT_EQ(report.at("referenceCharacters"), 17);
    EXPECT_EQ(report.at("characterErrors"), 4);
    EXPECT_EQ(report.at("cer"), 4.0 / 17);
    EXPECT_EQ(report.at("numericCells"), 2);
    EXPECT_EQ(report.at("numericAccuracy"), 0.5);
    EXPECT_EQ(report.at("exactCells"), 2);
    EXPECT_EQ(report.at("cellExactMatch"), 2.0 / 6);
    EXPECT_EQ(report.at("filledEmptyCells"), 1);
    EXPECT_EQ(report.at("lostNonemptyCells"), 1);
    EXPECT_EQ(report.at("correctStructureTables"), 1);
    const auto& diff = report.at("differences").at(0);
    EXPECT_EQ(diff.at("type"), "text");
    EXPECT_EQ(diff.at("expected"), "Я😀");
    EXPECT_EQ(diff.at("actual"), "ё😀");
}

TEST(Quality, RecoversAfterMissingTableRowAndCell) {
    const auto ref = Json::parse(
        R"([{"page":2,"table":[["1"]]}, {"page":2,"table":[["a"],["b"],["c","d","e"],["f"]]}, {"page":2,"table":[["end"]]}])");
    const auto got = Json::parse(
        R"([{"page":2,"table":[["a"],["c","e"],["f"]]}, {"page":2,"table":[["end"]]}])");
    const auto report = compare(ref, got);
    EXPECT_EQ(report.at("foundTables"), 2);
    EXPECT_EQ(report.at("missedTables"), 1);
    EXPECT_EQ(report.at("missingRows"), 2);
    EXPECT_EQ(report.at("missingCells"), 3);
    EXPECT_EQ(report.at("lostNonemptyCells"), 3);
    EXPECT_EQ(report.at("numericAccuracy"), 0);
    EXPECT_EQ(report.at("exactCells"), 5);
    EXPECT_EQ(report.at("cer"), 0);
    EXPECT_EQ(report.at("correctStructureTables"), 1);
    const auto& diffs = report.at("differences");
    ASSERT_EQ(diffs.size(), 3u) << report;
    EXPECT_EQ(diffs[0].at("type"), "missing_table");
    EXPECT_EQ(diffs[1].at("type"), "missing_row");
    EXPECT_EQ(diffs[2].at("type"), "missing_cell");
    EXPECT_EQ(diffs[2].at("page"), 2);
    EXPECT_EQ(diffs[2].at("table"), 2);
    EXPECT_EQ(diffs[2].at("row"), 3);
    EXPECT_EQ(diffs[2].at("column"), 2);
    EXPECT_EQ(diffs[2].at("actual"), nullptr);
    const auto reverse = compare(got, ref);
    for (const auto* result : {&report, &reverse}) {
        const auto& changes = result->at("differences");
        EXPECT_EQ(changes.at(0).at("actualRow"), nullptr);
        EXPECT_EQ(changes.at(0).at("actualColumn"), nullptr);
        EXPECT_EQ(changes.at(1).at("actualColumn"), nullptr);
    }
    EXPECT_EQ(reverse.at("extraTables"), 1);
    EXPECT_EQ(reverse.at("extraRows"), 2);
    EXPECT_EQ(reverse.at("extraCells"), 3);
    EXPECT_EQ(reverse.at("exactCells"), 5);
}

TEST(Quality, ReportsRetainedPageShiftWithoutTextErrors) {
    auto ref = Json::parse(R"([{"page":1,"table":[["a"]]}, {"page":2,"table":[["b"]]}])");
    const auto report = compare(ref, Json::parse(R"([{"page":1,"table":[["b"]]}])"));
    EXPECT_EQ(report.at("exactCells"), 1);
    EXPECT_EQ(report.at("differences").at(1).at("type"), "page_changed");
    EXPECT_EQ(report.at("differences").at(1).at("actualRow"), nullptr);
    EXPECT_EQ(report.at("differences").at(1).at("actualColumn"), nullptr);
    EXPECT_EQ(report.at("structureAccuracy"), 0);
}

TEST(Quality, RejectsInvalidInputAndDoesNotInventEmptyScores) {
    const auto empty = Json::array();
    const auto report = compare(empty, empty);
    for (auto key : {"cellExactMatch", "cer", "numericAccuracy", "structureAccuracy"})
        EXPECT_EQ(report.at(key), nullptr);
    EXPECT_THROW(compare(empty, Json::object()), std::invalid_argument);
    EXPECT_THROW(compare(Json::parse(R"([{"page":1,"table":[[1]]}])"), empty),
                 std::invalid_argument);
    EXPECT_THROW(compare(Json::parse(R"([{"page":0,"table":[]}])"), empty), std::invalid_argument);
}
} // namespace
