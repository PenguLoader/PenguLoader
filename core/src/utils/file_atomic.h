#pragma once

// Replace a file's contents so a reader sees the old file or the new one,
// never half of either. Shared by the DataStore writer and the writable-JSON
// `$write` binding.
//
// Deliberately free of any CEF dependency so it can be unit-tested without a
// CEF checkout, like `browser/path_guard.h`.

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>

#ifdef _WIN32
#   include <windows.h>
#else
#   include <unistd.h>
#endif

namespace file
{
    /// Write `length` bytes to a temp file beside `target`, then move that
    /// over `target`. A process killed mid-write leaves `target` whole and at
    /// most a stray `.tmp.*` beside it. The temp lives in the same directory
    /// so the move stays on one volume (what makes rename atomic on POSIX).
    ///
    /// Each call has a temp name of its own (process id and a counter), so two
    /// writers of one target, in this process or in two, never share a temp:
    /// with a shared name one could truncate or delete the other's. Writers in
    /// this process also take turns, since Windows refuses a replace that
    /// meets another one on the same target.
    /// @returns false if any step failed; `target` is then unchanged.
    inline bool write_file_atomic(const std::filesystem::path &target,
                                  const void *buffer, size_t length)
    {
        static std::mutex one_at_a_time;
        static std::atomic<unsigned> counter{0};
#ifdef _WIN32
        const unsigned long pid = GetCurrentProcessId();
#else
        const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
        std::filesystem::path tmp_path(target);
        tmp_path += ".tmp." + std::to_string(pid) + "." + std::to_string(counter++);

        std::lock_guard<std::mutex> lock(one_at_a_time);

        FILE *fp = nullptr;
#ifdef _WIN32
        _wfopen_s(&fp, tmp_path.c_str(), L"wb");
#else
        fp = fopen(tmp_path.c_str(), "wb");
#endif
        if (fp == nullptr)
            return false;

        bool ok = fwrite(buffer, 1, length, fp) == length;
        ok = fclose(fp) == 0 && ok;

#ifdef _WIN32
        ok = ok && MoveFileExW(tmp_path.c_str(), target.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
        ok = ok && std::rename(tmp_path.c_str(), target.c_str()) == 0;
#endif

        if (!ok)
        {
            std::error_code ec;  // best-effort cleanup
            std::filesystem::remove(tmp_path, ec);
        }

        return ok;
    }
}
