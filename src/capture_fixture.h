#pragma once

#include "capture.h"

#include <cstddef>

class CaptureFixture {
public:
    CaptureFixture();

    bool IsEnabled() const { return enabled_; }
    bool Read(Frame& out, RECT& desktop) const;
    bool Write(HGLOBAL dib, std::size_t dibBytes, HGLOBAL png, std::size_t pngBytes) const;

private:
    bool enabled_ = false;
    wchar_t name_[MAX_PATH]{};
};
