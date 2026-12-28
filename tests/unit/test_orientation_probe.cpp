#include "ocr/orientation_probe.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include <vector>

namespace parsing::text_layer_pdf {
namespace {
using Turn = image::QuarterTurn;
using testing::ElementsAre;

// A word box covers the first 'covered' of 100 ink columns. Use the real first-pass score.
Candidate reading(const std::string& text, float confidence = 95, int covered = 100) {
    const cv::Rect area(0, 0, 100, 60);
    const CellLayout layout{area,
                            tesseract::PSM_SINGLE_LINE,
                            cv::Mat1b(area.size(), uchar{255}),
                            area,
                            60,
                            false,
                            false,
                            area};
    Candidate candidate{layout.mode, Preparation::Gray, {}, {}};
    if (!text.empty()) candidate.words.push_back({{0, 0, covered, area.height}, text, confidence});
    evaluate(candidate, layout, 300);
    return candidate;
}

TEST(OrientationProbe, WordBeatsConfidentSingleGlyphAndStopsAfterPair) {
    std::vector<Turn> tried;
    const auto probe = detail::compare_turns(TextAxis::Vertical, [&](Turn turn) {
        tried.push_back(turn);
        return turn == Turn::clockwise ? reading("Я", 100) : reading("Книга", 89);
    });
    EXPECT_THAT(tried, ElementsAre(Turn::clockwise, Turn::counterclockwise));
    EXPECT_EQ(probe.calls, 2u);
    EXPECT_EQ(probe.correction, Turn::counterclockwise);
    EXPECT_EQ(probe.reason, ProbeReason::Decisive);
    EXPECT_FALSE(probe.scores[0]);
    EXPECT_FALSE(probe.scores[2]);
    EXPECT_GT(probe.scores[3], probe.scores[1]);
}

TEST(OrientationProbe, WeakWrongAxisFallsBackWithoutRepeatingTurns) {
    std::vector<Turn> tried;
    const auto probe = detail::compare_turns(TextAxis::Horizontal, [&](Turn turn) {
        tried.push_back(turn);
        if (turn == Turn::identity) return reading("cut", 99, 45);
        if (turn == Turn::half) return reading("|..,", 99);
        if (turn == Turn::clockwise) return reading("−0012,50%");
        return reading("");
    });
    EXPECT_THAT(tried,
                ElementsAre(Turn::identity, Turn::half, Turn::clockwise, Turn::counterclockwise));
    EXPECT_EQ(probe.calls, 4u);
    EXPECT_EQ(probe.correction, Turn::clockwise);
}

TEST(OrientationProbe, UnknownAxisAlwaysReadsFourAndCountsOnlyActualAttempts) {
    std::vector<Turn> tried;
    const auto probe =
        detail::compare_turns(TextAxis::Unknown, [&](Turn turn) -> std::optional<Candidate> {
            tried.push_back(turn);
            if (turn == Turn::half) return std::nullopt;
            return turn == Turn::identity ? reading("Word") : reading("");
        });
    EXPECT_THAT(tried,
                ElementsAre(Turn::identity, Turn::clockwise, Turn::half, Turn::counterclockwise));
    EXPECT_EQ(probe.calls, 3u);
    EXPECT_FALSE(probe.scores[2]);
    EXPECT_TRUE(probe.scores[1]);
    EXPECT_EQ(probe.correction, Turn::identity);
}

TEST(OrientationProbe, TiesAndNearTiesAcrossEitherPairAbstain) {
    for (float other : {95.f, 91.f}) {
        const auto probe = detail::compare_turns(TextAxis::Vertical, [&](Turn turn) {
            if (turn == Turn::clockwise) return reading("Test");
            if (turn == Turn::counterclockwise) return reading("Тест", other);
            return reading("");
        });
        EXPECT_EQ(probe.calls, 4u);
        EXPECT_FALSE(probe.correction);
        EXPECT_EQ(probe.reason, ProbeReason::Ambiguous);
        if (other == 95) {
            EXPECT_EQ(probe.scores[1], probe.scores[3]);
        }
    }
    const auto cross = detail::compare_turns(TextAxis::Unknown, [](Turn turn) {
        return reading(turn == Turn::identity ? "0012" : turn == Turn::clockwise ? "2100" : "");
    });
    EXPECT_EQ(cross.calls, 4u);
    EXPECT_FALSE(cross.correction);
    EXPECT_EQ(cross.reason, ProbeReason::Ambiguous);
}

TEST(OrientationProbe, IdenticalOppositeReadingsCannotWinOnConfidence) {
    const auto probe = detail::compare_turns(TextAxis::Horizontal, [](Turn turn) {
        if (turn == Turn::identity) return reading("808", 99);
        if (turn == Turn::half) return reading("808", 60);
        return reading("");
    });
    EXPECT_EQ(probe.calls, 4u);
    EXPECT_FALSE(probe.correction);
    EXPECT_EQ(probe.reason, ProbeReason::Symmetric);
}

TEST(OrientationProbe, EmptySparseNoisyAndLowQualityReadingsCannotVote) {
    for (const auto& candidate :
         {reading(""), reading("я", 100), reading("..,−%"), reading("|||x||"),
          reading("ab|cd", 100), reading("data", 40), reading("data", 99, 50)}) {
        SCOPED_TRACE(candidate.text);
        const auto probe = detail::compare_turns(TextAxis::Horizontal, [&](Turn turn) {
            return turn == Turn::identity ? candidate : reading("");
        });
        EXPECT_EQ(probe.calls, 4u);
        EXPECT_FALSE(probe.correction);
        EXPECT_EQ(probe.reason, candidate.text.empty() ? ProbeReason::Empty : ProbeReason::Weak);
    }
}

TEST(OrientationProbe, OneLayoutCannotEstablishAMargin) {
    const auto probe =
        detail::compare_turns(TextAxis::Horizontal, [](Turn turn) -> std::optional<Candidate> {
            if (turn == Turn::identity) return reading("Word");
            return std::nullopt;
        });
    EXPECT_EQ(probe.calls, 1u);
    EXPECT_FALSE(probe.correction);
    EXPECT_EQ(probe.reason, ProbeReason::Weak);
}

TEST(OrientationProbe, PaleOnlyCropKeepsAllStrokeLevelsForLayout) {
    cv::Mat1b pale(80, 120, uchar{255});
    pale(cv::Rect(25, 16, 20, 33)).setTo(235);
    pale(cv::Rect(60, 16, 20, 33)).setTo(241);
    pale(12, 72) = 250;
    const auto before = pale.clone();
    const auto pixels = detail::prepare_probe(pale, 300);
    const auto layout = analyze_cell(pixels, 300);
    ASSERT_TRUE(layout);
    EXPECT_EQ(layout->text.size(), cv::Size(55, 37));
    EXPECT_EQ(cv::countNonZero(layout->ink), 2 * 20 * 33 + 1);
    EXPECT_EQ(cv::norm(pale, before, cv::NORM_INF), 0);
}

TEST(OrientationProbe, TrimsOnlyBackgroundAndDoesNotBorrowNeighbouringPixels) {
    cv::Mat1b page(100, 200, uchar{0});
    auto crop = page(cv::Rect(5, 5, 180, 90));
    crop.setTo(255);
    crop(cv::Rect(0, 30, 12, 2)).setTo(231);
    crop(cv::Rect(25, 16, 20, 33)).setTo(0);
    crop(4, 33) = 240;
    crop(52, 48) = 242;
    const auto before = page.clone();
    const auto padded = detail::prepare_probe(crop, 300);
    const auto extent = cv::boundingRect(padded < 255);
    EXPECT_GT(extent.x, 0);
    EXPECT_GT(extent.y, 0);
    EXPECT_EQ(padded.cols - extent.br().x, extent.x);
    EXPECT_EQ(padded.rows - extent.br().y, extent.y);
    EXPECT_LT(padded.cols, crop.cols);
    ASSERT_EQ(extent.size(), cv::Size(49, 49));
    EXPECT_EQ(cv::norm(padded(extent), crop(cv::Rect(0, 4, 49, 49)), cv::NORM_INF), 0);
    EXPECT_EQ(cv::norm(page, before, cv::NORM_INF), 0);
}
} // namespace
} // namespace parsing::text_layer_pdf
