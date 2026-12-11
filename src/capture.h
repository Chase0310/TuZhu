#pragma once

#include <windows.h>

#include <cstdint>
#include <vector>

struct Frame {
    int width = 0;
    int height = 0;
    // Rows run top to bottom. Each uint32_t stores BGRA bytes with alpha 255.
    std::vector<std::uint32_t> pixels;
};

// On success, desktop is the frame's rectangle in virtual-screen coordinates.
bool CaptureDesktop(Frame& out, RECT& desktop);

// local uses half-open coordinates relative to the top-left of the source frame.
bool CropFrame(const Frame& source, RECT local, Frame& out);

// owner must be a window owned by the caller. A false result can be retried.
bool CopyFrame(HWND owner, const Frame& image);
