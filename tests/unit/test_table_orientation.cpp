#include "pipeline/table_orientation.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <algorithm>

namespace parsing::process_pdf::detail {
namespace {
using Turn = image::QuarterTurn;
using Vote = std::optional<Turn>;
using testing::ElementsAre;
using text_layer_pdf::OrientationProbe;
using text_layer_pdf::OrientationSample;
using text_layer_pdf::ProbeReason;
constexpr auto upright = Turn::identity, right = Turn::clockwise, half = Turn::half,
               left = Turn::counterclockwise;

OrientationProbe reading(Vote vote) {
    return {vote, vote ? ProbeReason::Decisive : ProbeReason::Weak, vote ? 2u : 4u};
}

TableOrientation decide(const std::vector<Vote>& votes) {
    std::vector<OrientationSample> samples;
    for (size_t i = 0; i < votes.size(); ++i) samples.push_back({i, {}});
    return ocr_orientation(samples, [&](const auto& cell) { return reading(votes.at(cell.cell)); });
}

TEST(TableOrientation, AllFourTurnsCanWinWithExactlyFiveReliableVotes) {
    for (auto turn : {upright, right, half, left}) {
        SCOPED_TRACE(static_cast<int>(turn));
        const auto result = decide({turn, {}, turn, turn, {}, {}, turn, turn});
        EXPECT_EQ(result.correction, turn);
        EXPECT_EQ(result.method, OrientationMethod::ocr);
        EXPECT_EQ(result.reason, "ocrConsensus");
        EXPECT_EQ(result.samples, 8u);
        EXPECT_EQ(result.reliable_votes, 5u);
        EXPECT_EQ(result.votes.at(static_cast<size_t>(turn) / 90), 5u);
        EXPECT_DOUBLE_EQ(result.agreement, 1);
        EXPECT_EQ(result.probe_calls, 22u);
    }
}

TEST(TableOrientation, SparseAndSilentGroupsDoNotDefaultToUprightOrInheritVotes) {
    EXPECT_EQ(decide({half, half, half, half, half}).correction, half);
    const auto empty = decide({});
    EXPECT_FALSE(empty.correction);
    EXPECT_EQ(empty.reason, "noSamples");
    EXPECT_EQ(empty.probe_calls, 0u);
    const auto silent = decide({{}, {}, {}});
    EXPECT_FALSE(silent.correction);
    EXPECT_EQ(silent.reason, "noReliableVotes");
    EXPECT_EQ(silent.samples, 3u);
    EXPECT_EQ(silent.reliable_votes, 0u);
    EXPECT_EQ(silent.probe_calls, 12u);
    EXPECT_DOUBLE_EQ(silent.agreement, 0);
    const auto sparse = decide({upright, upright, upright, upright});
    EXPECT_FALSE(sparse.correction);
    EXPECT_EQ(sparse.reason, "insufficientVotes");
    EXPECT_THAT(sparse.votes, ElementsAre(4, 0, 0, 0));
    EXPECT_DOUBLE_EQ(sparse.agreement, 1);
    EXPECT_EQ(decide({upright, right, upright, upright, upright}).correction, upright);
}

TEST(TableOrientation, NoTieBreakerAndNoRoundingAcrossAgreementOrLeadThresholds) {
    const auto tie = decide({left, half, left, half, left, half});
    EXPECT_FALSE(tie.correction);
    EXPECT_EQ(tie.reason, "tiedVotes");
    EXPECT_DOUBLE_EQ(tie.agreement, 0.5);
    const auto close = decide({right, right, right, upright, upright});
    EXPECT_FALSE(close.correction);
    EXPECT_EQ(close.reason, "insufficientLead");
    // Exactly twice the runner-up still falls short of 70% agreement.
    const auto below = decide({right, right, right, right, left, left});
    EXPECT_FALSE(below.correction);
    EXPECT_EQ(below.reason, "insufficientAgreement");
    const auto exact =
        decide({right, left, right, half, right, upright, right, right, right, right});
    EXPECT_EQ(exact.correction, right);
    EXPECT_EQ(exact.samples, 10u);
    EXPECT_THAT(exact.votes, ElementsAre(1, 7, 1, 1));
    EXPECT_DOUBLE_EQ(exact.agreement, 0.7);
}

TEST(TableOrientation, ExaminesTheWholeBatchButNeverStartsOneAfterConsensus) {
    const auto first = decide({left, left, left, left, left, left, right, {}, half, half});
    EXPECT_EQ(first.correction, left);
    EXPECT_EQ(first.samples, 8u);
    EXPECT_THAT(first.votes, ElementsAre(0, 1, 0, 6));
    std::vector<Vote> split{left, left, left, left, left, right, right, right};
    split.insert(split.end(), {left, left, left, {}});
    split.insert(split.end(), 4, right); // Another batch would undo the consensus.
    const auto second = decide(split);
    EXPECT_EQ(second.correction, left);
    EXPECT_EQ(second.samples, 12u);
    EXPECT_EQ(second.reliable_votes, 11u);
    EXPECT_THAT(second.votes, ElementsAre(0, 3, 0, 8));
    EXPECT_EQ(second.probe_calls, 26u);
}

TEST(TableOrientation, RepeatedPhysicalIdsCannotSupplySupportOrConsumeBatchSlots) {
    std::vector<OrientationSample> samples;
    for (size_t i : {9, 3, 9, 8, 3, 7, 2, 4, 1, 6, 9, 5, 6, 0}) samples.push_back({i, {}});
    std::vector<size_t> seen;
    const auto result = ocr_orientation(samples, [&](const auto& sample) {
        seen.push_back(sample.cell);
        return reading(sample.cell >= 7 || sample.cell == 3 || sample.cell == 5 ? Vote{half}
                                                                                : std::nullopt);
    });
    EXPECT_THAT(seen, ElementsAre(9, 3, 8, 7, 2, 4, 1, 6, 5, 0));
    EXPECT_EQ(result.samples, 10u);
    EXPECT_EQ(result.reliable_votes, 5u);
    EXPECT_EQ(result.probe_calls, 30u);
    EXPECT_EQ(result.correction, half);
}

TEST(TableOrientation, NeverProbesPastTwentyEvenIfAnotherBatchWouldDecide) {
    std::vector<Vote> votes(24);
    std::fill(votes.begin() + 16, votes.end(), half);
    const auto result = decide(votes);
    EXPECT_EQ(result.samples, 20u);
    EXPECT_EQ(result.reliable_votes, 4u);
    EXPECT_EQ(result.probe_calls, 72u);
    EXPECT_FALSE(result.correction);
    EXPECT_EQ(result.reason, "insufficientVotes");
}
} // namespace
} // namespace parsing::process_pdf::detail
