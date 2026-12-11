#include "capture.h"

#include <iostream>
#include <limits>
#include <vector>

namespace {

bool Check(bool condition, const char* message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

}  // namespace

int main() {
    const Frame source{4, 3, {
        0xff102030u, 0xff102031u, 0xff102032u, 0xff102033u,
        0xff203040u, 0xff203041u, 0xff203042u, 0xff203043u,
        0xff304050u, 0xff304051u, 0xff304052u, 0xff304053u,
    }};

    Frame cropped;
    const std::vector<std::uint32_t> expected{0xff203041u, 0xff203042u, 0xff304051u, 0xff304052u};
    if (!Check(CropFrame(source, RECT{1, 1, 3, 3}, cropped), "Crop inside the frame failed") ||
        !Check(cropped.width == 2 && cropped.height == 2 && cropped.pixels == expected,
               "Crop must preserve row order, stride and BGRA values")) return 1;

    const RECT invalid[] = {
        {-1, 0, 2, 2}, {0, -1, 2, 2}, {0, 0, 5, 2}, {0, 0, 2, 4},
        {2, 0, 2, 1}, {0, 2, 1, 2}, {3, 0, 1, 1}, {0, 2, 1, 1},
        {0, 0, std::numeric_limits<LONG>::max(), std::numeric_limits<LONG>::max()},
    };
    for (const auto rectangle : invalid) {
        if (!Check(!CropFrame(source, rectangle, cropped), "Invalid rectangle was accepted") ||
            !Check(cropped.width == 2 && cropped.height == 2 && cropped.pixels == expected,
                   "Failed crop changed the previous result")) return 1;
    }

    Frame invalidSource{2, 3, {0xff000000u}};
    if (!Check(!CropFrame(invalidSource, RECT{0, 0, 1, 1}, cropped), "Invalid source frame was accepted") ||
        !Check(CropFrame(source, RECT{0, 0, 4, 3}, cropped) && cropped.pixels == source.pixels,
               "Crop did not include the entire frame")) return 1;

    Frame overlapping = source;
    if (!Check(CropFrame(overlapping, RECT{3, 2, 4, 3}, overlapping), "In-place crop failed") ||
        !Check(overlapping.width == 1 && overlapping.height == 1 &&
                   overlapping.pixels == std::vector<std::uint32_t>{source.pixels.back()},
               "A one-pixel crop at the right and bottom edges lost its pixel") ||
        !Check(!CopyFrame(nullptr, cropped), "Copy without a clipboard owner was accepted")) return 1;

    return 0;
}
