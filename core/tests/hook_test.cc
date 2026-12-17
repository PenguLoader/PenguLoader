#include "doctest.h"

#include "hook.h"

#include <atomic>
#include <thread>
#include <vector>

// hook.h hooks a function in the import tables of the process's exe and of
// libcef.dll. Here the exe is this test binary, so the functions hooked are
// ones it imports itself: the three Windows functions core hooks.

namespace
{
    std::atomic<int> g_calls{0};

    hook::Hook<decltype(&ShowWindow)> Old_ShowWindow;
    BOOL WINAPI Hooked_ShowWindow(HWND hwnd, int cmd)
    {
        g_calls++;
        return Old_ShowWindow(hwnd, cmd);
    }

    hook::Hook<decltype(&SetWindowPos)> Old_SetWindowPos;
    BOOL WINAPI Hooked_SetWindowPos(HWND hwnd, HWND after, int x, int y, int cx, int cy, UINT flags)
    {
        g_calls++;
        // What core does for the client's window: swallow the call.
        if (after == HWND_TOPMOST)
            return TRUE;
        return Old_SetWindowPos(hwnd, after, x, y, cx, cy, flags);
    }

    hook::Hook<decltype(&CreateProcessW)> Old_CreateProcessW;
    BOOL WINAPI Hooked_CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa,
        LPSECURITY_ATTRIBUTES ta, BOOL inherit, DWORD flags, LPVOID env, LPCWSTR dir,
        LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi)
    {
        g_calls++;
        return Old_CreateProcessW(app, cmd, pa, ta, inherit, flags, env, dir, si, pi);
    }

    // Not imported by anything: a function of this binary.
    volatile int g_seven = 7;
    __declspec(noinline) int seven()
    {
        return g_seven;
    }
    int Hooked_Seven()
    {
        return 0;
    }
}

TEST_CASE("an imported function runs the hook, which reaches the original")
{
    g_calls = 0;
    REQUIRE(Old_ShowWindow.hook(&ShowWindow, Hooked_ShowWindow));

    // No window: the original fails, having run.
    SetLastError(0);
    CHECK_FALSE(ShowWindow(nullptr, SW_HIDE));
    CHECK(GetLastError() == ERROR_INVALID_WINDOW_HANDLE);
    CHECK(g_calls == 1);

    // The original alone: the hook does not run.
    CHECK_FALSE(Old_ShowWindow(nullptr, SW_HIDE));
    CHECK(g_calls == 1);
}

TEST_CASE("a hook can answer without calling the original")
{
    g_calls = 0;
    REQUIRE(Old_SetWindowPos.hook(&SetWindowPos, Hooked_SetWindowPos));

    CHECK(SetWindowPos(nullptr, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE));
    CHECK_FALSE(SetWindowPos(nullptr, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE));
    CHECK(g_calls == 2);
}

TEST_CASE("CreateProcessW can be hooked")
{
    g_calls = 0;
    REQUIRE(Old_CreateProcessW.hook(&CreateProcessW, Hooked_CreateProcessW));

    // Nothing to run: the original fails, having run.
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    CHECK_FALSE(CreateProcessW(nullptr, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi));
    CHECK(g_calls == 1);
}

TEST_CASE("a hook installs once, and refuses what it cannot hook")
{
    hook::Hook<decltype(&ShowWindow)> other;
    CHECK_FALSE(other.hook(nullptr, Hooked_ShowWindow));
    CHECK_FALSE(other.hook(&ShowWindow, nullptr));
    CHECK_FALSE(other.hook("no-such-module.dll", "nothing", Hooked_ShowWindow));

    // Installed by the first case.
    CHECK_FALSE(Old_ShowWindow.hook(&ShowWindow, Hooked_ShowWindow));

    // A function nothing imports is left alone, and the hook stays unused.
    hook::Hook<decltype(&seven)> local;
    CHECK_FALSE(local.hook(&seven, Hooked_Seven));
    CHECK(seven() == 7);
}

TEST_CASE("threads call a hooked function at the same time")
{
    // Old_ShowWindow is installed by the first case.
    g_calls = 0;
    constexpr int kThreads = 4, kCalls = 20000;
    std::atomic<int> wrong{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; t++)
        threads.emplace_back([&] {
            for (int i = 0; i < kCalls; i++)
                if (ShowWindow(nullptr, SW_HIDE))
                    wrong++;
        });
    for (auto &thread : threads)
        thread.join();

    CHECK(wrong == 0);
    CHECK(g_calls == kThreads * kCalls);
}

TEST_CASE("return_zero makes a function answer zero")
{
    CHECK(seven() == 7);
    REQUIRE(hook::return_zero(reinterpret_cast<void *>(&seven)));
    CHECK(seven() == 0);
    CHECK_FALSE(hook::return_zero(nullptr));
}
