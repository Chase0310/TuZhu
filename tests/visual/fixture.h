#pragma once

#include "capture.h"
#include "model.h"
#include "toolbar.h"

#include <array>
#include <filesystem>
#include <functional>

namespace visual {

constexpr imglable::Size sceneSize{1440, 900};

// Reference points use the native 96 DPI fixture. Every run scales them with the source image.
constexpr std::array<imglable::Rect, 15> objectBoxes{{
    {1254, 6, 1440, 52}, {1151, 183, 1376, 233},
    {280, 303, 451, 356}, {506, 303, 677, 356}, {732, 303, 903, 356},
    {958, 303, 1129, 356}, {1184, 303, 1355, 356},
    {280, 473, 455, 522}, {547, 473, 722, 522},
    {1102, 473, 1351, 522}, {280, 615, 483, 668}, {593, 615, 822, 668},
    {798, 98, 1237, 145}, {280, 761, 455, 811}, {562, 761, 792, 811},
}};

struct KeyArea {
    imglable::Rect bounds;
    std::uint32_t background;
};

// Background colors let the test distinguish title and button ink from geometric padding.
constexpr std::array<KeyArea, 21> keyAreas{{
    {{35, 95, 210, 165}, 0x1c2238}, {{276, 91, 615, 153}, 0xf5f6fa},
    {{1281, 21, 1422, 42}, 0xe9e1fa}, {{1177, 196, 1363, 222}, 0xf2e9ff},
    {{313, 314, 422, 343}, 0x40365d}, {{1225, 315, 1323, 341}, 0xe6eef9},
    {{303, 486, 412, 510}, 0xe8edf8}, {{569, 485, 693, 509}, 0xf2eaf8},
    {{1125, 486, 1326, 509}, 0xf4eee4}, {{302, 626, 459, 658}, 0xe8edf8},
    {{306, 775, 429, 799}, 0x40365d}, {{930, 775, 1346, 825}, 0xffffff},
    {{282, 229, 510, 243}, 0xffffff}, {{282, 429, 360, 449}, 0xffffff},
    {{282, 455, 459, 471}, 0xffffff}, {{282, 585, 379, 604}, 0xffffff},
    {{282, 730, 361, 749}, 0xffffff}, {{282, 203, 361, 224}, 0xffffff},
    {{538, 314, 639, 343}, 0xeee9f8}, {{765, 314, 867, 343}, 0xeee9f8},
    {{994, 314, 1097, 343}, 0xf6eef3},
}};

int at(int value, float scale);
imglable::Rect scaled(imglable::Rect rect, float scale);
Frame paintFrame(int width, int height, const std::function<void(ID2D1RenderTarget*)>& draw);
Frame makeScene(float scale);
Frame makePreview(const Frame& annotated, const imglable::Model& model, float scale);
Frame grayscale(Frame frame);
void save(const Frame& image, const std::filesystem::path& path);

}  // namespace visual
