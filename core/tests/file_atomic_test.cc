#include "doctest.h"

#include "utils/file_atomic.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

// The DataStore writer and the writable-JSON `$write` both replace their file
// through this, so a client killed mid-write keeps the old file whole.

static std::string read_all(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

struct TempDir
{
    fs::path path = fs::temp_directory_path() / "pengu-tests-file-atomic";

    TempDir()
    {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

TEST_CASE("an atomic write replaces the whole file and leaves nothing beside it")
{
    TempDir dir;
    const fs::path target = dir.path / "datastore";

    const std::string longer = R"({"theme":{"accent":"#ff0000","blur":true},"plugins":["a","b","c"]})";
    REQUIRE(file::write_file_atomic(target, longer.data(), longer.size()));
    CHECK(read_all(target) == longer);

    const std::string shorter = R"({"a":1})";
    REQUIRE(file::write_file_atomic(target, shorter.data(), shorter.size()));
    CHECK(read_all(target) == shorter);

    CHECK(std::distance(fs::directory_iterator(dir.path), fs::directory_iterator()) == 1);
}

TEST_CASE("a failed atomic write leaves the target as it was")
{
    TempDir dir;
    const fs::path target = dir.path / "datastore";
    const std::string old = R"({"kept":true})";
    REQUIRE(file::write_file_atomic(target, old.data(), old.size()));

    // A directory with something in it cannot be replaced by a file: the
    // temp is written, the move fails, and the temp is taken away again.
    const fs::path blocked = dir.path / "blocked";
    fs::create_directory(blocked);
    REQUIRE(file::write_file_atomic(blocked / "inside", old.data(), old.size()));

    const std::string fresh = "{}";
    CHECK_FALSE(file::write_file_atomic(blocked, fresh.data(), fresh.size()));
    CHECK(fs::is_directory(blocked));
    CHECK(read_all(blocked / "inside") == old);
    CHECK(read_all(target) == old);
    CHECK(std::distance(fs::directory_iterator(dir.path), fs::directory_iterator()) == 2);
}

TEST_CASE("two writers of one file each leave it whole")
{
    TempDir dir;
    const fs::path target = dir.path / "shared.json";
    const std::string a(4096, 'a'), b(64, 'b');

    std::atomic<int> failed{0};
    auto writer = [&](const std::string &body) {
        for (int i = 0; i < 200; i++)
            if (!file::write_file_atomic(target, body.data(), body.size()))
                failed++;
    };
    std::thread first(writer, std::cref(a)), second(writer, std::cref(b));
    first.join();
    second.join();

    CHECK(failed == 0);
    const std::string last = read_all(target);
    CHECK((last == a || last == b));
    CHECK(std::distance(fs::directory_iterator(dir.path), fs::directory_iterator()) == 1);
}
