#include "io/cli_integer.h"
#include <gtest/gtest.h>
#include <cstddef>
#include <limits>
#include <string>

namespace {
using parsing::cli::parse_unsigned_decimal;
constexpr const char* message = "Invalid integer option";

template <typename Integer> class CliInteger : public ::testing::Test {};
using IntegerTypes = ::testing::Types<int, std::size_t>;
TYPED_TEST_SUITE(CliInteger, IntegerTypes);

TYPED_TEST(CliInteger, ParsesDecimalValuesAndLeadingZeroes) {
    EXPECT_EQ(parse_unsigned_decimal<TypeParam>("0", message), 0);
    EXPECT_EQ(parse_unsigned_decimal<TypeParam>("00042", message), 42);
    EXPECT_EQ(parse_unsigned_decimal<TypeParam>("1001", message), 1001)
        << "Option-specific ranges must remain the core's responsibility";
    EXPECT_EQ(parse_unsigned_decimal<TypeParam>(std::string(100, '0') + "42", message), 42);
}

TYPED_TEST(CliInteger, ParsesMaximumRepresentableValue) {
    const auto maximum = std::to_string(std::numeric_limits<TypeParam>::max());
    EXPECT_EQ(parse_unsigned_decimal<TypeParam>(maximum, message),
              std::numeric_limits<TypeParam>::max());
}

TYPED_TEST(CliInteger, RejectsInvalidSyntaxWithCallerMessage) {
    for (const std::string value :
         {"", "+1", "-1", " 1", "1 ", "\t1", "1\n", "1.0", "1e2", "0x10", "12x"}) {
        SCOPED_TRACE(::testing::Message() << "input=" << ::testing::PrintToString(value));
        try {
            parse_unsigned_decimal<TypeParam>(value, message);
            ADD_FAILURE() << "Only nonempty ASCII decimal digits may parse";
        } catch (const std::runtime_error& error) {
            EXPECT_STREQ(error.what(), message);
        }
    }
}

TYPED_TEST(CliInteger, RejectsOverflow) {
    const auto maximum = std::to_string(std::numeric_limits<TypeParam>::max());
    for (const auto& value : {maximum + "0", std::string(100, '9')}) {
        SCOPED_TRACE(value);
        EXPECT_THROW(parse_unsigned_decimal<TypeParam>(value, message), std::out_of_range);
    }
}
} // namespace
