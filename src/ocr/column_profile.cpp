#include "ocr/column_profile.h"
#include <regex>
#include <string>

namespace parsing::text_layer_pdf {
namespace {
using View = std::string_view;
using Kind = Content;
constexpr int max_key_bytes = 128;
constexpr View digits = "0123456789";

// Normalize spaces only in the short classification key, never in the reading.
std::string key(View text) {
    std::string result;
    while (!text.empty()) {
        size_t space = 0;
        if (text.front() == ' ')
            space = 1;
        else if (text.substr(0, 2) == " ")
            space = 2;
        else if (text.substr(0, 3) == " ")
            space = 3;
        if (!space)
            result += text.front();
        else if (!result.empty() && result.back() != ' ')
            result += ' ';
        text.remove_prefix(space ? space : 1);
    }
    if (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

bool compatible(Kind expected, Kind actual) noexcept {
    return expected == actual || (expected == Kind::Decimal && actual == Kind::Integer);
}

// Only consider a single ambiguous glyph. Preserve every digit, separator,
// sign and other literal byte, including those in identifiers and units.
bool plausible(View text, Kind expected, View alternative = {}) {
    if (text.size() > max_key_bytes || text.find_first_of(digits) == View::npos) return false;
    for (size_t i = 0; i < text.size(); ++i) {
        for (View glyph : {"О", "о", "З", "В", "O", "I", "S", "l", "B", "|"}) {
            if (text.substr(i, glyph.size()) != glyph) continue;
            const auto suffix = text.substr(i + glyph.size());
            if (!alternative.empty()) {
                if (alternative.size() == i + 1 + suffix.size() &&
                    alternative.substr(0, i) == text.substr(0, i) &&
                    digits.find(alternative[i]) != View::npos &&
                    alternative.substr(i + 1) == suffix)
                    return true;
                continue;
            }
            // Probe syntax, not the value of the glyph. Never export this key.
            const auto probe = std::string(text.substr(0, i)) + '1' + std::string(suffix);
            if (compatible(expected, classify(probe))) return true;
        }
    }
    return false;
}
} // namespace

Content classify(View text) {
    if (text.size() > max_key_bytes || text.find_first_of("\r\n") != View::npos)
        return Kind::Unknown;
    const auto value = key(text);
    if (value.empty() || value == "-" || value == "–" || value == "—" || value == "−")
        return Kind::Unknown;
    if (value.find_first_of(digits) == View::npos) return Kind::Text;
    static const std::regex date(
        R"(((0?[1-9]|[12][0-9]|3[01])([./-])(0?[1-9]|1[0-2])\3([0-9]{2}|[0-9]{4})|[0-9]{4}([./-])(0?[1-9]|1[0-2])\6(0?[1-9]|[12][0-9]|3[01])))");
    if (std::regex_match(value, date)) return Kind::Date;
    static const std::regex dimension(R"((М|M)?[0-9]+([.,][0-9]+)? ?(×|x|х) ?[0-9]+([.,][0-9]+)?)");
    if (std::regex_match(value, dimension)) return Kind::Measurement;
    static const std::regex number(
        R"((\()?([+\-]|−)? ?(₽|\$|€|£|USD|EUR|RUB)? ?([0-9]{1,3}( [0-9]{3})+|[0-9]+)([.,][0-9]+)? ?(₽|\$|€|£|руб\.?|USD|EUR|RUB|%|кг|г|м|мм|см|м²|м³|л|шт\.?|kg|g|m|mm|cm|ml|°C)?(\))?)");
    std::smatch m;
    if (std::regex_match(value, m, number) && m[1].matched == m[8].matched &&
        !(m[3].matched && m[7].matched)) {
        if (m[7] == "%") return Kind::Percentage;
        static const std::regex currency(R"(₽|\$|€|£|руб\.?|USD|EUR|RUB)");
        if (m[3].matched || (m[7].matched && std::regex_match(m[7].first, m[7].second, currency)))
            return Kind::Currency;
        if (m[7].matched) return Kind::Measurement;
        if (m[6].matched) return Kind::Decimal;
        if (value.size() > 1 && value.front() == '0' && value.find(' ') == View::npos)
            return Kind::Identifier;
        return Kind::Integer;
    }
    static const std::regex code(R"(([A-Za-z]|\xD0[\x90-\xBF]|\xD1[\x80-\x8F]|Ё|ё|[0-9_/-])+)");
    if (std::regex_match(value, code)) return Kind::Identifier;
    return Kind::Text;
}

void ColumnProfile::observe(View text, size_t row) {
    const auto kind = classify(text);
    if (kind == Kind::Unknown || (row == 0 && kind == Kind::Text)) return;
    ++counts[kind];
    ++samples;
}

Content ColumnProfile::type() const {
    constexpr int min_samples = 2;
    if (samples < min_samples) return Kind::Unknown;
    if (counts.size() == 1) return counts.begin()->first;
    if (counts.size() == 2 && counts.count(Kind::Integer) && counts.count(Kind::Decimal))
        return Kind::Decimal;
    return Kind::Mixed;
}

bool suspect(const Candidate& first, Content type) {
    if (type == Kind::Unknown || type == Kind::Mixed || type == Kind::Text ||
        first.score >= profile_score || compatible(type, classify(first.text)))
        return false;
    return plausible(first.text, type);
}

size_t select_contextual(const std::vector<Candidate>& candidates, Content type) {
    const auto best = select_candidate(candidates);
    // Both independent retries must agree before the column can influence selection.
    if (!best || candidates.size() != max_attempts || candidates[1].text != candidates[2].text ||
        candidates[1].doubtful || candidates[2].doubtful || candidates[1].score < profile_score ||
        candidates[2].score < profile_score)
        return 0;
    const auto& next = candidates[best];
    return compatible(type, classify(next.text)) &&
                   plausible(candidates.front().text, type, next.text)
               ? best
               : 0;
}
} // namespace parsing::text_layer_pdf
