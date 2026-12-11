#include "capture.h"
#include "model.h"
#include "paint.h"

#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>

using imglable::Model;
using imglable::Tool;
using Microsoft::WRL::ComPtr;

namespace {
Frame filled(int width, int height, std::uint32_t color) {
    return {width, height, std::vector<std::uint32_t>(static_cast<std::size_t>(width) * height, color)};
}

bool intersects(const RECT& first, const RECT& second) {
    return first.top < second.bottom && first.bottom > second.top &&
           first.left < second.right && first.right > second.left;
}

std::uint32_t pixel(const Frame& frame, int x, int y) {
    return frame.pixels[static_cast<std::size_t>(y) * frame.width + x];
}

unsigned gray(std::uint32_t color) {
    return (54 * ((color >> 16) & 255) + 183 * ((color >> 8) & 255) + 19 * (color & 255)) / 256;
}

void checkBounds(const Painter& painter, const Model& model) {
    const auto& labels = painter.labels();
    assert(labels.size() == model.annotations().size());
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const RECT label = labels[i];
        assert(label.left >= 0 && label.right <= model.selection().width);
        assert(label.top >= 0 && label.bottom <= model.selection().height);
        assert(label.left < label.right && label.top < label.bottom);
        for (std::size_t j = 0; j < i; ++j) assert(!intersects(label, labels[j]));
    }
}

void checkNeedsNoDrawing() {
    Model model({64, 48});
    Painter painter;
    Frame image = filled(64, 48, 0xffdcc8ba);
    for (std::size_t i = 0; i < image.pixels.size(); ++i) image.pixels[i] ^= i;
    const auto original = image.pixels;
    assert(painter.compose(image, model));
    assert(image.pixels == original && painter.labels().empty());
}

void checkMixedToolsAndGrayscale() {
    Model model({900, 540});
    assert(model.addBox({738, 0, 900, 47}).accepted);
    assert(model.addBox({50, 65, 250, 114}).accepted);
    assert(model.selectTool(Tool::Reference));
    assert(model.addBox({50, 160, 170, 204}).accepted);
    assert(model.addBox({210, 160, 330, 204}).accepted);
    assert(model.addBox({370, 160, 490, 204}).accepted);
    assert(model.addBox({530, 160, 650, 204}).accepted);
    assert(model.addBox({690, 160, 810, 204}).accepted);
    assert(model.editNote(4, L"统一高度和圆角"));
    assert(model.endGroup());
    assert(model.addBox({70, 264, 190, 311}).accepted);
    assert(model.addBox({225, 267, 355, 305}).accepted);
    assert(model.selectTool(Tool::Delete));
    assert(model.addBox({400, 265, 492, 308}).accepted);
    assert(model.selectTool(Tool::Move));
    assert(model.addBox({555, 270, 650, 310}).accepted);
    assert(model.addBox({720, 270, 816, 310}).accepted);
    assert(model.selectTool(Tool::Add));
    const auto added = model.addBox({0, 402, 195, 454});
    assert(added.accepted && added.editIndex);
    assert(model.editNote(*added.editIndex, L"增加搜索框，提示文字为搜索项目"));
    assert(model.selectAddMode(imglable::AddMode::Reference));
    assert(model.addBox({406, 488, 529, 540}).accepted);
    assert(model.addBox({560, 488, 693, 540}).accepted);
    assert(model.editNote(14, L"新增同样式的“另存为”按钮"));
    assert(model.canFinish());

    Painter painter;
    assert(painter.layout(model, 1.0f));
    checkBounds(painter, model);
    auto original = filled(900, 540, 0xff000000);
    for (int y = 0; y < original.height; ++y) {
        for (int x = 0; x < original.width; ++x) {
            // Distinct rows and channels catch a flipped frame and RGB/BGR mismatches.
            original.pixels[static_cast<std::size_t>(y) * original.width + x] =
                0xff000000 | ((150 + y % 60) << 16) | ((143 + x % 100) << 8) | (165 + y % 15);
        }
    }
    auto image = original;
    assert(painter.compose(image, model));
    assert(image.pixels != original.pixels);
    checkBounds(painter, model);

    for (std::size_t i = 0; i < painter.labels().size(); ++i) {
        const auto rect = painter.labels()[i];
        const auto box = model.annotations()[i].box;
        int dark = 0;
        int pale = 0;
        for (LONG y = rect.top + 4; y < rect.bottom - 4; ++y) {
            for (LONG x = rect.left + 6; x < rect.right - 6; ++x) {
                const auto luma = gray(pixel(image, x, y));
                dark += luma < 45;
                pale += luma > 220;
            }
        }
        assert(dark > 100 && pale > 15);
        assert(pixel(image, (box.left + box.right) / 2, (box.top + box.bottom) / 2) ==
               pixel(original, (box.left + box.right) / 2, (box.top + box.bottom) / 2));
    }
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            if (pixel(image, x, y) == pixel(original, x, y)) continue;
            const auto touches = [&](const auto& rect) {
                return x >= rect.left - 1 && x <= rect.right && y >= rect.top - 1 && y <= rect.bottom;
            };
            assert(std::any_of(painter.labels().begin(), painter.labels().end(), touches) ||
                   std::any_of(painter.markers().begin(), painter.markers().end(), touches) ||
                   std::any_of(model.annotations().begin(), model.annotations().end(),
                               [&](const auto& annotation) { return touches(annotation.box); }));
        }
    }
    assert(std::all_of(image.pixels.begin(), image.pixels.end(),
                       [](const auto p) { return (p >> 24) == 255; }));
}

void checkSolidAndDashed() {
    Painter painter;
    Model model({480, 215});
    assert(model.selectTool(Tool::Move));
    assert(model.addBox({34, 67, 176, 124}).accepted);
    assert(model.addBox({270, 67, 412, 124}).accepted);
    auto image = filled(480, 215, 0xff919191);
    assert(painter.compose(image, model));
    int changedSolid = 0;
    int changedDashed = 0;
    for (int x = 10; x < 130; ++x) {
        changedSolid += pixel(image, 34 + x, 68) != 0xff919191;
        changedDashed += pixel(image, 270 + x, 68) != 0xff919191;
    }
    assert(changedSolid == 120 && changedDashed > 40 && changedDashed < 100);
}

void checkLongAndUnfittableNotes() {
    Painter painter;
    Model model({260, 250});
    assert(model.addBox({220, 183, 260, 250}).accepted);
    assert(painter.layout(model, 1.25f));
    const auto height = painter.labels()[0].bottom - painter.labels()[0].top;
    assert(model.editNote(0, L"增加搜索框并保留边距。自动折行以展示完整内容。\n"
                             L"SearchProjectIdentifierWithoutAnySpaces1234567890 😀"));
    assert(painter.layout(model, 1.25f));
    checkBounds(painter, model);
    assert(painter.labels()[0].bottom - painter.labels()[0].top > height * 2);
    assert(model.moveLabel(0, {259, 249}));
    assert(painter.layout(model, 1.25f));
    assert(painter.labels()[0].right == 260 && painter.labels()[0].bottom == 250);

    auto image = filled(260, 250, 0xffe2dbc9);
    assert(painter.compose(image, model));
    const auto painted = image.pixels;
    assert(model.editNote(0, std::wstring(5000, L'字')));
    assert(!painter.layout(model, 1.25f));
    assert(painter.labels()[0].bottom > painter.labels()[0].top);
    assert(!painter.compose(image, model));
    assert(image.pixels == painted);
}

void checkPlacementAroundManualLabels() {
    Painter painter;
    Model model({360, 210});
    for (int i = 0; i < 4; ++i) assert(model.addBox({140, 84, 190, 126}).accepted);
    assert(model.moveLabel(0, {115, 45}));
    assert(painter.layout(model, 1));
    checkBounds(painter, model);
    assert(painter.labels()[0].left == 115 && painter.labels()[0].top == 45);
    assert(model.moveLabel(1, {115, 45}));
    assert(!painter.layout(model, 1));
    auto image = filled(360, 210, 0xffe4ecf0);
    assert(!painter.compose(image, model));
    assert(model.undo());
    assert(painter.compose(image, model));
}

void checkPlacementAvoidsOriginalTexturedArea() {
    const RECT selection{48, 33, 368, 253};
    Frame source = filled(440, 300, 0xffededed);
    for (LONG y = selection.top + 73; y < selection.top + 116; ++y) {
        for (LONG x = selection.left + 10; x < selection.right - 10; ++x) {
            if ((x / 2) % 2 == 0) {
                source.pixels[static_cast<std::size_t>(y) * source.width + x] = 0xff202030;
            }
        }
    }
    const auto originalPixels = source.pixels;
    Model model({320, 220});
    assert(model.addBox({140, 118, 210, 150}).accepted);
    Painter painter;
    assert(painter.layout(model, 1));
    const RECT automatic = painter.labels()[0];
    assert(automatic.top >= 73 && automatic.bottom <= 118);
    painter.setBackground(source, selection);
    assert(source.pixels == originalPixels);
    assert(painter.layout(model, 1));
    const RECT preferred = painter.labels()[0];
    assert(preferred.top > 150);

    Frame result = filled(320, 220, 0);
    for (int y = 0; y < result.height; ++y) {
        const auto offset = static_cast<std::size_t>(selection.top + y) * source.width + selection.left;
        std::copy_n(source.pixels.begin() + offset, result.width,
                    result.pixels.begin() + static_cast<std::size_t>(y) * result.width);
    }
    assert(painter.compose(result, model));
    assert(EqualRect(&painter.labels()[0], &preferred));
    for (int y = 73; y < 116; ++y) {
        for (int x = 0; x < result.width; ++x) {
            assert(pixel(result, x, y) == pixel(source, selection.left + x, selection.top + y));
        }
    }

    assert(model.moveLabel(0, {automatic.left, automatic.top}));
    assert(painter.layout(model, 1));
    assert(EqualRect(&painter.labels()[0], &automatic));
    assert(model.undo());
    painter.setBackground(source, {});
    assert(painter.layout(model, 1));
    assert(EqualRect(&painter.labels()[0], &automatic));
}

void checkAvoidsCrowdedFramesAndDetachedMarkers() {
    Painter painter;
    Model model({640, 380});
    assert(model.selectAddMode(imglable::AddMode::Reference));
    assert(model.addBox({142, 101, 210, 149}).accepted);
    assert(model.addBox({485, 100, 560, 155}).accepted);
    assert(model.selectTool(Tool::Design));
    assert(model.addBox({22, 68, 141, 179}).accepted);
    assert(model.addBox({211, 60, 350, 170}).accepted);
    assert(model.addBox({125, 0, 260, 99}).accepted);
    assert(model.addBox({110, 150, 260, 240}).accepted);
    assert(painter.layout(model, 2));
    checkBounds(painter, model);
    for (const auto& label : painter.labels()) {
        for (const auto& item : model.annotations()) {
            const auto box = item.box;
            assert(!intersects(label, RECT{box.left, box.top, box.right, box.bottom}));
        }
    }

    assert(model.moveLabel(1, {374, 286}));
    assert(painter.layout(model, 2));
    checkBounds(painter, model);
    const auto marker = painter.markers()[1];
    assert(marker.right - marker.left > 42);
    for (const auto& label : painter.labels()) assert(!intersects(marker, label));
    for (const auto& item : model.annotations()) {
        const auto box = item.box;
        assert(!intersects(marker, RECT{box.left, box.top, box.right, box.bottom}));
    }
    auto frame = filled(640, 380, 0xffe2dacb);
    assert(painter.compose(frame, model));
    assert(pixel(frame, (marker.left + marker.right) / 2, marker.top + 5) != 0xffe2dacb);
}

void checkPreviewMatchesComposition() {
    Painter painter;
    Model model({320, 210});
    assert(model.selectTool(Tool::Move));
    assert(model.addBox({35, 40, 130, 92}).accepted);
    assert(model.addBox({212, 110, 320, 162}).accepted);
    assert(model.editNote(1, L"移动后对齐右侧"));
    assert(painter.layout(model, 1.25f));
    auto image = filled(320, 210, 0xffb0826b);
    assert(painter.compose(image, model));

    constexpr int offsetX = 13;
    constexpr int offsetY = 17;
    constexpr int width = 350;
    constexpr int height = 240;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    assert(SUCCEEDED(initialized));
    {
        ComPtr<IWICImagingFactory> wic;
        ComPtr<IWICBitmap> bitmap;
        ComPtr<ID2D1Factory> direct2D;
        assert(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(wic.GetAddressOf()))));
        assert(SUCCEEDED(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA,
                                           WICBitmapCacheOnLoad, bitmap.GetAddressOf())));
        assert(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, direct2D.GetAddressOf())));
        {
            ComPtr<ID2D1RenderTarget> target;
            const auto properties = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            assert(SUCCEEDED(direct2D->CreateWicBitmapRenderTarget(bitmap.Get(), properties,
                                                                 target.GetAddressOf())));
            target->BeginDraw();
            target->Clear(D2D1::ColorF(0xb0826b));
            target->SetTransform(D2D1::Matrix3x2F::Translation(offsetX, offsetY));
            painter.draw(target.Get(), model);
            assert(SUCCEEDED(target->EndDraw()));
        }
        ComPtr<IWICBitmapLock> lock;
        WICRect area{offsetX, offsetY, image.width, image.height};
        assert(SUCCEEDED(bitmap->Lock(&area, WICBitmapLockRead, lock.GetAddressOf())));
        UINT stride = 0;
        UINT size = 0;
        BYTE* bytes = nullptr;
        assert(SUCCEEDED(lock->GetStride(&stride)));
        assert(SUCCEEDED(lock->GetDataPointer(&size, &bytes)));
        const auto rowSize = static_cast<std::size_t>(image.width) * sizeof(std::uint32_t);
        assert(stride * (image.height - 1) + rowSize <= size);
        for (int y = 0; y < image.height; ++y) {
            assert(std::memcmp(bytes + stride * y,
                               image.pixels.data() + y * image.width, rowSize) == 0);
        }
    }
    CoUninitialize();
}

void checkCompositionUsesAnnotationLanguage() {
    using imglable::Language;
    const auto compose = [](Language ui, Language annotation) {
        Painter painter;
        Model model({480, 280}, ui, annotation);
        assert(model.selectAddMode(imglable::AddMode::Reference));
        assert(model.addBox({30, 25, 105, 80}).accepted);
        assert(model.addBox({305, 25, 390, 80}).accepted);
        assert(model.editNote(1, L"增补 / Add a label"));
        assert(model.noteFor(1) == L"增补 / Add a label");
        assert(model.moveLabel(0, {20, 165}));
        assert(model.moveLabel(1, {270, 165}));
        auto frame = filled(480, 280, 0xffe2dacb);
        assert(painter.compose(frame, model));
        checkBounds(painter, model);
        assert(!IsRectEmpty(&painter.markers()[0]));
        assert(!IsRectEmpty(&painter.markers()[1]));
        return frame.pixels;
    };

    const auto chinese = Language::SimplifiedChinese;
    const auto english = Language::English;
    assert(compose(chinese, english) == compose(english, english));
    assert(compose(english, chinese) != compose(english, english));
}
}  // namespace

int main() {
    checkNeedsNoDrawing();
    checkMixedToolsAndGrayscale();
    checkSolidAndDashed();
    checkLongAndUnfittableNotes();
    checkPlacementAroundManualLabels();
    checkPlacementAvoidsOriginalTexturedArea();
    checkAvoidsCrowdedFramesAndDetachedMarkers();
    checkPreviewMatchesComposition();
    checkCompositionUsesAnnotationLanguage();
}
