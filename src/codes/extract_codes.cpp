#include "io/files.h"
#include "codes/extract_codes.h"

namespace parsing::extract_codes {

std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

size_t value_count(const std::string& code) {
    if (code == "1210" || code == "1230" || code == "1400" || code == "1500") return 3;
    if (code == "2330" || code == "2400" || code == "4100" || code == "4200" || code == "4300")
        return 2;
    return 0;
}

Json extract_codes(const Json& tables) {
    if (!tables.is_array()) throw std::runtime_error("Expected an array of tables.");
    Json result = Json::array();
    for (const auto& entry : tables) {
        if (!entry.is_object() || !entry.contains("table") || !entry.at("table").is_array())
            throw std::runtime_error("Expected an object with a table array.");
        for (const auto& row : entry.at("table")) {
            if (!row.is_array()) throw std::runtime_error("Expected a table row array.");
            for (const auto& cell : row) {
                if (!cell.is_string() && !cell.is_null() && !cell.is_number())
                    throw std::runtime_error("Expected a string, number, or null cell.");
            }
            for (size_t column = 0; column < row.size(); ++column) {
                const auto& cell = row[column];
                const std::string code =
                    cell.is_string() ? trim(cell.get<std::string>()) : cell.dump();
                const size_t count = value_count(code);
                if (!count) continue;
                Json values = Json::array();
                for (size_t offset = 1; offset <= count; ++offset) {
                    if (column + offset >= row.size() || row[column + offset].is_null()) {
                        values.push_back(nullptr);
                        continue;
                    }
                    const auto& value = row[column + offset];
                    if (value.is_string()) {
                        const auto text = value.get<std::string>();
                        values.push_back(trim(text).empty() ? Json(nullptr) : Json(text));
                    } else {
                        values.push_back(value.dump());
                    }
                }
                result.push_back({{"code", code}, {"values", values}});
                // The following cells are values, even if a value equals a target code.
                break;
            }
        }
    }
    return result;
}

void process_json(const fs::path& input) {
    if (input.is_absolute() || !fs::is_regular_file(input))
        throw std::runtime_error("Pass a relative path to an existing JSON file.");
    fs::path name = input.filename();
    name.replace_extension(".json");
    const fs::path output = fs::path("output/codes") / name;
    if (fs::exists(fs::symlink_status(output)))
        throw std::runtime_error("Output already exists; move or remove it first: " +
                                 output.string());
    std::ifstream in(input, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open input JSON.");
    const auto result = extract_codes(Json::parse(in));
    fs::create_directories(output.parent_path());
    io::Temporary temporary_owner(output.string() + ".tmp.XXXXXX", false,
                                  "Cannot create temporary JSON file.");
    const fs::path& temporary = temporary_owner.path();
    try {
        std::ofstream out;
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(temporary, std::ios::binary);
        out << result.dump(2) << '\n';
        out.close();
        io::publish(temporary, output);
        fs::remove(temporary);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::extract_codes
