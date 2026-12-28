#include "pipeline/table_orientation.h"
#include "pdf/coordinates.h"
#include <algorithm>
#include <set>

namespace parsing::process_pdf::detail {
namespace {
constexpr size_t min_ocr_percent = 70, min_ocr_lead = 2;

void evaluate_batch(TableOrientation& result) {
    if (!result.reliable_votes) {
        result.reason = "noReliableVotes";
        return;
    }
    const auto best = std::max_element(result.votes.begin(), result.votes.end());
    size_t runner_up = 0;
    for (auto it = result.votes.begin(); it != result.votes.end(); ++it)
        if (it != best) runner_up = std::max(runner_up, *it);

    result.agreement = static_cast<double>(*best) / result.reliable_votes;
    if (result.reliable_votes < min_ocr_votes)
        result.reason = "insufficientVotes";
    else if (*best == runner_up)
        result.reason = "tiedVotes";
    else if (*best < min_ocr_lead * runner_up)
        result.reason = "insufficientLead";
    else if (*best * 100 < min_ocr_percent * result.reliable_votes)
        result.reason = "insufficientAgreement";
    else {
        result.correction = static_cast<image::QuarterTurn>(90 * (best - result.votes.begin()));
        result.reason = "ocrConsensus";
    }
}
} // namespace

TableOrientation ocr_orientation(const std::vector<text_layer_pdf::OrientationSample>& samples,
                                 const ProbeCell& probe) {
    TableOrientation result;
    std::set<size_t> seen;
    auto next = samples.begin();
    while (next != samples.end()) {
        const auto end = text_layer_pdf::orientation_batch_end(result.samples, samples.size());
        if (end == result.samples) break;
        while (next != samples.end() && result.samples < end) {
            const auto& sample = *next++;
            if (!seen.insert(sample.cell).second) continue;
            const auto evidence = probe(sample);
            ++result.samples;
            result.probe_calls += evidence.calls;
            if (!evidence.correction) continue;
            ++result.reliable_votes;
            ++result.votes.at(static_cast<size_t>(*evidence.correction) / 90);
        }
        evaluate_batch(result);
        if (result.correction) break;
    }
    return result;
}

TableOrientation table_orientation(const std::vector<tables_to_json::GridCell>& group,
                                   const cv::Mat& gray, const cv::Mat& binary, bool adaptive,
                                   text_layer_pdf::WorkerOcr& worker, OrientationTrace* trace) {
    const auto native =
        native_orientation(group, gray, binary, adaptive, trace ? &trace->native : nullptr);
    if (trace) {
        trace->native_reason = native.reason;
        trace->probes.clear();
    }
    if (native.correction) {
        const auto count = native.votes.at(static_cast<size_t>(*native.correction) / 90);
        return {native.correction,
                OrientationMethod::native,
                native.reason,
                native.mapped_cells,
                native.reliable_cells,
                native.votes,
                static_cast<double>(count) / native.reliable_cells,
                0};
    }

    // Start a fresh tally. Even a usable native cell can be sampled again as an image.
    const auto samples = text_layer_pdf::orientation_samples(group, binary, gray, pdf::default_dpi);
    return ocr_orientation(samples, [&](const auto& sample) {
        const auto evidence = text_layer_pdf::probe_orientation(gray(sample.crop), sample.hint.axis,
                                                                worker, pdf::default_dpi);
        if (trace) trace->probes.push_back({sample, evidence});
        return evidence;
    });
}
} // namespace parsing::process_pdf::detail
