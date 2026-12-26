#include "io/files.h"
#include "io/subprocess.h"
#include <fstream>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <iterator>
#include <sys/wait.h>

namespace fs = std::filesystem;
using namespace parsing::io;

namespace {

std::string read_bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input.is_open()) throw std::runtime_error("cannot read published output");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

TEST(Io, PublishesWithoutReplacingExistingFilesOrSymlinks) {
    Temporary directory((fs::temp_directory_path() / "parsing-io-XXXXXX").string(), true,
                        "temporary directory");
    Temporary file((directory.path() / "file-XXXXXX").string(), false, "temporary file");
    Temporary replacement((directory.path() / "replacement-XXXXXX").string(), false,
                          "replacement file");
    std::ofstream(file.path(), std::ios::binary) << "complete";
    std::ofstream(replacement.path(), std::ios::binary) << "replaced";
    ASSERT_EQ(read_bytes(file.path()), "complete");
    ASSERT_EQ(read_bytes(replacement.path()), "replaced");
    const auto output = directory.path() / "result";
    publish(file.path(), output);
    EXPECT_EQ(read_bytes(output), "complete");
    EXPECT_THAT([&] { publish(replacement.path(), output); },
                testing::Throws<fs::filesystem_error>(
                    testing::Property(&fs::filesystem_error::code,
                                      testing::Eq(std::make_error_code(std::errc::file_exists)))));
    EXPECT_EQ(read_bytes(output), "complete");
    const auto link = directory.path() / "dangling";
    fs::create_symlink("missing", link);
    EXPECT_THROW(publish(replacement.path(), link), fs::filesystem_error);
    ASSERT_TRUE(fs::is_symlink(link));
    EXPECT_EQ(fs::read_symlink(link), "missing");
}

TEST(Io, CleansTemporarySourcesAndDirectoriesButPreservesPublishedOutput) {
    fs::path removed_directory;
    {
        Temporary directory((fs::temp_directory_path() / "parsing-io-XXXXXX").string(), true,
                            "temporary directory");
        removed_directory = directory.path();
        const auto output = directory.path() / "result";
        fs::path removed;
        {
            Temporary file((directory.path() / "file-XXXXXX").string(), false, "temporary file");
            removed = file.path();
            std::ofstream(file.path(), std::ios::binary) << "complete";
            ASSERT_EQ(read_bytes(file.path()), "complete");
            publish(file.path(), output);
        }
        EXPECT_FALSE(fs::exists(removed));
        EXPECT_EQ(read_bytes(output), "complete");
    }
    EXPECT_FALSE(fs::exists(removed_directory));
}

TEST(Io, CleansTemporaryFileOnPublicationConflictDuringUnwinding) {
    Temporary directory((fs::temp_directory_path() / "parsing-io-XXXXXX").string(), true,
                        "temporary directory");
    const auto output = directory.path() / "result";
    fs::path staging;
    EXPECT_THROW(
        {
            Temporary file((directory.path() / "file-XXXXXX").string(), false, "temporary file");
            staging = file.path();
            std::ofstream(output) << "other writer";
            publish(staging, output);
        },
        fs::filesystem_error);
    EXPECT_FALSE(fs::exists(staging));
    EXPECT_EQ(read_bytes(output), "other writer");
}

TEST(Io, ReportsTemporaryCreationErrorCode) {
    EXPECT_THAT([] { Temporary invalid("invalid-pattern", false, "temporary file"); },
                testing::Throws<std::system_error>(testing::Property(
                    &std::system_error::code,
                    testing::Eq(std::make_error_code(std::errc::invalid_argument)))));
}

TEST(Io, PreservesSubprocessArgumentBoundaries) {
    const auto status = run_process(
        "/usr/bin/test", {"spaces ; $(false)", "=", "spaces ; $(false)"}, false, "start", "wait");
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST(Io, ReportsMissingExecutableStatus) {
    const auto status = run_process("/missing/parsing-program", {}, false, "start", "wait");
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 127);
}

TEST(Io, ReportsSubprocessFailureStatus) {
    const auto status = run_process("false", {}, true, "start", "wait");
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_NE(WEXITSTATUS(status), 0);
}

} // namespace
