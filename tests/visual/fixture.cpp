#include "fixture.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

namespace visual {
namespace {

using Microsoft::WRL::ComPtr;
using D2D1::ColorF;
using D2D1::Point2F;
using D2D1::RectF;
using D2D1::RoundedRect;

void check(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        throw std::runtime_error(std::string(operation) + " HRESULT=" +
                                 std::to_string(static_cast<unsigned long>(result)));
    }
}

ComPtr<IWICImagingFactory> wicFactory() {
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&factory)), "WIC factory");
    return factory;
}

class Scene {
public:
    explicit Scene(ID2D1RenderTarget* target) : target_(target) {
        check(target_->CreateSolidColorBrush(ColorF(0x000000), &brush_), "fixture brush");
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(write_.GetAddressOf())), "DWrite factory");
    }

    void fill(float x, float y, float w, float h, unsigned rgb) {
        brush_->SetColor(ColorF(rgb));
        target_->FillRectangle(RectF(x, y, x + w, y + h), brush_.Get());
    }

    void rounded(float x, float y, float w, float h, float radius, unsigned rgb,
                 unsigned border) {
        const auto rect = RoundedRect(RectF(x, y, x + w, y + h), radius, radius);
        brush_->SetColor(ColorF(rgb));
        target_->FillRoundedRectangle(rect, brush_.Get());
        brush_->SetColor(ColorF(border));
        target_->DrawRoundedRectangle(rect, brush_.Get(), 1.0f);
    }

    void circle(float x, float y, float r, unsigned color) {
        brush_->SetColor(ColorF(color));
        target_->FillEllipse(D2D1::Ellipse(Point2F(x, y), r, r), brush_.Get());
    }

    void line(float x1, float y1, float x2, float y2, unsigned rgb, float width = 1.0f) {
        brush_->SetColor(ColorF(rgb));
        target_->DrawLine(Point2F(x1, y1), Point2F(x2, y2), brush_.Get(), width);
    }

    void text(float x, float y, float w, std::wstring_view value, float size,
              unsigned rgb, bool bold = false, bool center = false) {
        ComPtr<IDWriteTextFormat> format;
        check(write_->CreateTextFormat(L"Microsoft YaHei UI", nullptr,
                                      bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                      size, L"zh-cn", &format), "fixture font");
        check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "fixture text wrap");
        if (center) check(format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER), "fixture alignment");
        brush_->SetColor(ColorF(rgb));
        target_->DrawText(value.data(), static_cast<UINT32>(value.size()), format.Get(),
                          RectF(x, y, x + w, y + 45), brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void header(float x, float y, std::wstring_view title, std::wstring_view detail) {
        text(x, y, 420, title, 19, 0x1d243b, true);
        text(x, y + 28, 610, detail, 13, 0x626c82);
    }

    void button(std::size_t index, std::wstring_view value, unsigned fillColor,
                unsigned border, unsigned labelColor, float radius) {
        const auto box = objectBoxes[index];
        rounded(static_cast<float>(box.left + 7), static_cast<float>(box.top + 6),
                static_cast<float>(box.width() - 14), static_cast<float>(box.height() - 12),
                radius, fillColor, border);
        text(static_cast<float>(box.left), static_cast<float>(box.top + 15),
             static_cast<float>(box.width()), value, 15, labelColor, true, true);
    }

private:
    ID2D1RenderTarget* target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<IDWriteFactory> write_;
};

void drawWorkspace(Scene& s) {
    s.fill(0, 0, 1440, 900, 0xf5f6fa);
    s.fill(0, 0, 236, 900, 0x1c2238);
    s.fill(0, 0, 1440, 64, 0xfcfcfe);
    s.fill(0, 0, 236, 64, 0x191e32);
    s.line(236, 63.5f, 1440, 63.5f, 0xdfe2eb);

    s.rounded(25, 17, 31, 31, 8, 0xc4b3f4, 0xc4b3f4);
    s.line(34, 39, 40, 25, 0x322751, 1.8f);
    s.line(40, 25, 47, 39, 0x322751, 1.8f);
    s.line(36, 34, 45, 34, 0x322751, 1.8f);
    s.text(67, 19, 150, L"织序工作台", 19, 0xf6f4fd, true);
    s.text(275, 22, 465, L"工作台   /   项目空间   /   界面交付", 14, 0x5c657a);
    s.button(0, L"V2.4   界面验收", 0xe9e1fa, 0xe9e1fa, 0x47336e, 8);

    s.text(35, 97, 168, L"团队空间", 17, 0xf4effe, true);
    s.text(35, 127, 176, L"产品与设计 · 12 位成员", 12, 0xb2bbd2);
    s.line(33, 171, 201, 171, 0x363d58);
    const std::array<std::wstring_view, 4> menu{L"总览", L"项目空间", L"交付记录", L"组件库"};
    for (std::size_t i = 0; i < menu.size(); ++i) {
        const float y = 194.0f + 49.0f * static_cast<float>(i);
        if (i == 1) s.rounded(22, y - 1, 192, 39, 7, 0x393859, 0x393859);
        s.circle(44, y + 18, 3.5f, i == 1 ? 0xd4c1ff : 0x7680a0);
        s.text(59, y + 7, 145, menu[i], 15, i == 1 ? 0xf2eaff : 0xc7cce0, i == 1);
    }
    s.line(33, 802, 201, 802, 0x363d58);
    s.circle(48, 846, 16, 0x4b486d);
    s.text(34, 835, 27, L"林", 13, 0xe9ddff, true, true);
    s.text(73, 823, 141, L"林嘉 · 项目管理员", 13, 0xe2dcf3, true);
    s.text(73, 847, 141, L"团队工作区", 12, 0xadb5ce);

    s.text(276, 91, 420, L"项目交付面板", 32, 0x1b223a, true);
    s.text(277, 138, 500, L"整理验收意见、共享资源和项目版本。", 14, 0x606b83);
    s.rounded(1255, 100, 117, 42, 8, 0x3b315d, 0x3b315d);
    s.text(1255, 111, 117, L"新建项目", 15, 0xffffff, true, true);

    s.rounded(257, 173, 1125, 224, 12, 0xffffff, 0xe3e6ee);
    s.header(282, 200, L"交付操作", L"按当前进度提交、归档或分享项目材料。");
    s.button(1, L"本周       切换周视图", 0xf2e9ff, 0xe1d7f1, 0x4c3b6c, 4);
    s.line(282, 264, 1356, 264, 0xecedf3);
    s.button(2, L"提交评审", 0x40365d, 0x40365d, 0xffffff, 10);
    s.button(3, L"记录反馈", 0xeee9f8, 0xe4def0, 0x493d69, 3);
    s.button(4, L"上传文件", 0xeee9f8, 0xe4def0, 0x493d69, 16);
    s.button(5, L"导出清单", 0xf6eef3, 0xeadde6, 0x553d5d, 5);
    s.button(6, L"同步日历", 0xe6eef9, 0xdde6f1, 0x33466a, 0);

    s.rounded(257, 413, 1125, 143, 12, 0xffffff, 0xe3e6ee);
    s.header(282, 425, L"团队通知", L"选择通知方式并维护历史公告。");
    s.button(7, L"发送通知", 0xe8edf8, 0xdde5f1, 0x344767, 9);
    s.button(8, L"定时提醒", 0xf2eaf8, 0xede2f4, 0x513e64, 4);
    s.button(9, L"旧版公告入口", 0xf4eee4, 0xeee2ce, 0x604f37, 7);

    s.rounded(257, 570, 1125, 130, 12, 0xffffff, 0xe3e6ee);
    s.text(282, 581, 405, L"附件与共享", 19, 0x1d243b, true);
    s.button(10, L"下载附件", 0xe8edf8, 0xdde5f1, 0x344767, 8);
    s.text(949, 632, 355, L"附件链接对项目成员可见", 14, 0x626c82);

    s.rounded(257, 713, 1125, 146, 12, 0xffffff, 0xe3e6ee);
    s.text(282, 726, 405, L"修改记录", 19, 0x1d243b, true);
    s.button(13, L"保存", 0x40365d, 0x40365d, 0xffffff, 9);
    s.line(905, 760, 905, 829, 0xecedf3);
    s.circle(954, 785, 14, 0xe9e2f7);
    s.text(944, 775, 21, L"周", 12, 0x513e64, true, true);
    s.text(978, 773, 300, L"周晴更新了界面交付说明", 15, 0x303853, true);
    s.text(978, 799, 300, L"今天 09:18  ·  已保存为草稿", 12, 0x69728a);

    s.text(1131, 873, 252, L"织序工作台   ·   设计交付", 12, 0x69728a);
}

}  // namespace

int at(int value, float scale) {
    return static_cast<int>(std::lround(static_cast<float>(value) * scale));
}

imglable::Rect scaled(imglable::Rect rect, float scale) {
    return {at(rect.left, scale), at(rect.top, scale), at(rect.right, scale), at(rect.bottom, scale)};
}

Frame paintFrame(int width, int height, const std::function<void(ID2D1RenderTarget*)>& draw) {
    ComPtr<ID2D1Factory> factory;
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D factory");
    const auto wic = wicFactory();
    ComPtr<IWICBitmap> bitmap;
    check(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                            &bitmap), "fixture bitmap");
    ComPtr<ID2D1RenderTarget> target;
    check(factory->CreateWicBitmapRenderTarget(bitmap.Get(), D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
            D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f), &target), "fixture render target");
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    draw(target.Get());
    check(target->EndDraw(), "draw fixture");

    Frame result{width, height, std::vector<std::uint32_t>(static_cast<std::size_t>(width) * height)};
    check(bitmap->CopyPixels(nullptr, width * 4, static_cast<UINT>(result.pixels.size() * 4),
                             reinterpret_cast<BYTE*>(result.pixels.data())), "fixture pixels");
    return result;
}

Frame makeScene(float scale) {
    return paintFrame(at(sceneSize.width, scale), at(sceneSize.height, scale), [&](ID2D1RenderTarget* t) {
        t->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        Scene scene(t);
        drawWorkspace(scene);
    });
}

Frame makePreview(const Frame& annotated, const imglable::Model& model, float scale) {
    const int x = at(47, scale);
    const int y = at(33, scale);
    const int width = at(1534, scale);
    const int height = at(1104, scale);
    const RECT selection{x, y, x + annotated.width, y + annotated.height};
    return paintFrame(width, height, [&](ID2D1RenderTarget* t) {
        Scene s(t);
        t->Clear(ColorF(0x33394b));
        s.rounded(static_cast<float>(x - 3), static_cast<float>(y - 3),
                  static_cast<float>(annotated.width + 6), static_cast<float>(annotated.height + 6),
                  3, 0x6a6385, 0xb7aaf3);
        ComPtr<ID2D1Bitmap> screen;
        check(t->CreateBitmap(D2D1::SizeU(annotated.width, annotated.height), annotated.pixels.data(),
                              annotated.width * 4, D2D1::BitmapProperties(D2D1::PixelFormat(
                                  DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                              &screen), "preview screenshot");
        t->DrawBitmap(screen.Get(), RectF(static_cast<float>(selection.left),
                                          static_cast<float>(selection.top),
                                          static_cast<float>(selection.right),
                                          static_cast<float>(selection.bottom)));
        Toolbar toolbar;
        toolbar.layout({0, 0, width, height}, selection, scale, true);
        toolbar.draw(t, model, Action::None, model.hint(), false);
    });
}

Frame grayscale(Frame frame) {
    for (auto& pixel : frame.pixels) {
        const unsigned gray = (77 * ((pixel >> 16) & 255) + 150 * ((pixel >> 8) & 255) +
                               29 * (pixel & 255) + 128) >> 8;
        pixel = (pixel & 0xff000000) | (gray << 16) | (gray << 8) | gray;
    }
    return frame;
}

void save(const Frame& image, const std::filesystem::path& path) {
    const auto wic = wicFactory();
    ComPtr<IWICStream> stream;
    check(wic->CreateStream(&stream), "PNG stream");
    check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "PNG output file");
    ComPtr<IWICBitmapEncoder> encoder;
    check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder");
    check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "PNG stream encoding");
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame, nullptr), "PNG frame");
    check(frame->Initialize(nullptr), "PNG frame initialization");
    check(frame->SetSize(image.width, image.height), "PNG dimensions");
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    check(frame->SetPixelFormat(&format), "PNG pixel format");
    if (format != GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("unexpected PNG pixel format");
    check(frame->WritePixels(image.height, image.width * 4, static_cast<UINT>(image.pixels.size() * 4),
                             reinterpret_cast<BYTE*>(const_cast<std::uint32_t*>(image.pixels.data()))),
          "PNG pixels");
    check(frame->Commit(), "PNG frame commit");
    check(encoder->Commit(), "PNG commit");
}

}  // namespace visual
