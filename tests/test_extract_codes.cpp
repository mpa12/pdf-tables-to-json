#include "codes/extract_codes.h"
using namespace parsing::extract_codes;
#include <cstdlib>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        const auto input = Json::parse(R"json([{"page":1,"table":[
            ["Название", "1210", "1", "", "3", "ignored"],
            ["1230", "0"], ["1400"], ["1500", null, " \t", "(42)"],
            ["2330", "10", "20", "30"], ["2400", "1210", "2"],
            ["4100", "1 234", "строка\n\"текст\""], ["4200", "5"],
            ["4300", null, ""], ["11210", "9"], ["код 1210", "9"]
        ]}, {"page":2,"table":[[" 1210\n", 1, 2, 3], [2400, 0, null]]}])json");
        const auto expected = Json::parse(R"json([
            {"code":"1210","values":["1",null,"3"]},
            {"code":"1230","values":["0",null,null]},
            {"code":"1400","values":[null,null,null]},
            {"code":"1500","values":[null,null,"(42)"]},
            {"code":"2330","values":["10","20"]},
            {"code":"2400","values":["1210","2"]},
            {"code":"4100","values":["1 234","строка\n\"текст\""]},
            {"code":"4200","values":["5",null]},
            {"code":"4300","values":[null,null]},
            {"code":"1210","values":["1","2","3"]},
            {"code":"2400","values":["0",null]}
        ])json");
        require(extract_codes(input) == expected, "Extracted codes do not match");
        require(extract_codes(Json::array()).empty(), "Empty input must produce []");
        for (const auto* invalid : {"{}", "[{}]", "[{\"table\":[1]}]", "[{\"table\":[[true]]}]"}) {
            bool refused = false;
            try { extract_codes(Json::parse(invalid)); } catch (const std::exception&) { refused = true; }
            require(refused, "Invalid table structure must be rejected");
        }
        char pattern[] = "/tmp/extract-codes-test-XXXXXX";
        require(mkdtemp(pattern) != nullptr, "Cannot create test directory");
        const fs::path directory(pattern);
        const auto previous = fs::current_path();
        fs::current_path(directory);
        const fs::path source = "scan with spaces.json";
        { std::ofstream out(source); out << input; }
        process_json(source);
        Json saved;
        { std::ifstream in(fs::path("output/codes") / source); in >> saved; }
        require(saved == expected, "Output file does not match");
        bool refused = false;
        try { process_json(source); } catch (const std::exception&) { refused = true; }
        require(refused, "Existing output must not be overwritten");
        { std::ofstream out("invalid.json"); out << "[broken"; }
        refused = false;
        try { process_json("invalid.json"); } catch (const std::exception&) { refused = true; }
        require(refused && !fs::exists("output/codes/invalid.json"), "Invalid JSON must not create output");
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All code extraction tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
