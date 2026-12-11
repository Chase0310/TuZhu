#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "capture.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <thread>

int main() {
    if (GetEnvironmentVariableW(L"IMGLABEL_TEST_SURFACE", nullptr, 0) != 0) {
        std::fputs("Unset IMGLABEL_TEST_SURFACE before timing production capture.\n", stderr);
        return 2;
    }
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        std::fprintf(stderr, "SetProcessDpiAwarenessContext failed (%lu).\n", GetLastError());
        return 2;
    }

    using Clock = std::chrono::steady_clock;
    std::array<double, 21> milliseconds{};
    RECT desktop{};
    for (double& elapsed : milliseconds) {
        {
            Frame frame;
            const auto begin = Clock::now();
            if (!CaptureDesktop(frame, desktop)) {
                std::fputs("Production CaptureDesktop failed.\n", stderr);
                return 1;
            }
            elapsed = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        }  // No window, clipboard access, or output of the pixel buffer.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    std::printf("{\n  \"capture_width\": %ld,\n  \"capture_height\": %ld,\n  \"gdi_capture_ms\": [",
                desktop.right - desktop.left, desktop.bottom - desktop.top);
    const char* separator = "";
    for (const double elapsed : milliseconds) {
        std::printf("%s%.3f", separator, elapsed);
        separator = ", ";
    }
    std::puts("]\n}");
}
