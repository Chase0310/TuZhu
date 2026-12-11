#include "toolbar.h"

#include "model.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <initializer_list>
#include <limits>

namespace {

using Microsoft::WRL::ComPtr;
using imglable::Language;
namespace strings = imglable::strings;

constexpr int kWidth = 542;
constexpr int kBarHeight = 50;
constexpr int kModesTop = 56;
constexpr int kModesHeight = 39;
constexpr int kHintGap = 6;
constexpr int kHintHeight = 38;
constexpr int kMargin = 12;
constexpr int kSelectionGap = 12;

struct ButtonSpec {
    Action action;
    int left;
    int width;
    imglable::LocalizedText label;
};

constexpr ButtonSpec kButtons[] = {
    {Action::Design, 25, 87, strings::DesignMismatch},
    {Action::Reference, 114, 87, strings::ReferenceTool},
    {Action::Delete, 203, 63, strings::Delete},
    {Action::Move, 268, 63, strings::Move},
    {Action::Add, 333, 63, strings::Add},
    {Action::Undo, 412, 60, strings::Undo},
    {Action::Finish, 476, 59, strings::Finish},
    {Action::BlankAdd, 265, 106, strings::BlankAdd},
    {Action::ReferenceAdd, 373, 106, strings::ReferenceAdd},
};

bool contains(RECT rect, POINT point) {
    return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom;
}

bool sameRect(RECT left, RECT right) {
    return left.left == right.left && left.top == right.top &&
           left.right == right.right && left.bottom == right.bottom;
}

std::int64_t overlap(RECT left, RECT right) {
    const auto width = std::max(0L, std::min(left.right, right.right) - std::max(left.left, right.left));
    const auto height = std::max(0L, std::min(left.bottom, right.bottom) - std::max(left.top, right.top));
    return static_cast<std::int64_t>(width) * height;
}

D2D1_RECT_F box(RECT rect) {
    return D2D1::RectF(static_cast<float>(rect.left), static_cast<float>(rect.top),
                       static_cast<float>(rect.right), static_cast<float>(rect.bottom));
}

class Painter {
public:
    Painter(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush, float scale)
        : target_(target), brush_(brush), scale_(scale) {}

    void fill(D2D1_RECT_F rect, float radius, UINT32 color, float opacity = 1.0f) const {
        brush_->SetColor(D2D1::ColorF(color, opacity));
        target_->FillRoundedRectangle(D2D1::RoundedRect(rect, radius * scale_, radius * scale_), brush_);
    }

    void outline(D2D1_RECT_F rect, float radius, UINT32 color, float weight = 1.0f) const {
        brush_->SetColor(D2D1::ColorF(color));
        target_->DrawRoundedRectangle(D2D1::RoundedRect(rect, radius * scale_, radius * scale_),
                                      brush_, weight * scale_);
    }

    void surface(D2D1_RECT_F rect, float radius, UINT32 color, UINT32 border) const {
        auto shadow = rect;
        shadow.left -= 2.0f * scale_;
        shadow.top += 1.0f * scale_;
        shadow.right += 2.0f * scale_;
        shadow.bottom += 5.0f * scale_;
        fill(shadow, radius + 2.0f, 0x211C42, 0.07f);
        shadow.left += scale_;
        shadow.right -= scale_;
        shadow.bottom -= 2.0f * scale_;
        fill(shadow, radius + 1.0f, 0x211C42, 0.12f);
        fill(rect, radius, color);
        const auto inset = 0.5f * scale_;
        rect.left += inset;
        rect.top += inset;
        rect.right -= inset;
        rect.bottom -= inset;
        outline(rect, radius, border);
    }

    void line(D2D1_POINT_2F from, D2D1_POINT_2F to, UINT32 color, float weight) const {
        brush_->SetColor(D2D1::ColorF(color));
        target_->DrawLine(from, to, brush_, weight * scale_);
    }

    void dot(float x, float y, float radius, UINT32 color) const {
        brush_->SetColor(D2D1::ColorF(color));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius * scale_, radius * scale_), brush_);
    }

    void text(const wchar_t* value, UINT32 length, IDWriteTextFormat* format, D2D1_RECT_F rect,
              UINT32 color) const {
        if (format) {
            brush_->SetColor(D2D1::ColorF(color));
            target_->DrawText(value, length, format, rect, brush_, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

private:
    ID2D1RenderTarget* target_;
    ID2D1SolidColorBrush* brush_;
    float scale_;
};

struct Typography {
    ComPtr<IDWriteFactory> factory;
    ComPtr<IDWriteTextFormat> label;
    ComPtr<IDWriteTextFormat> hint;
    float scale = 0.0f;
    Language language = Language::SimplifiedChinese;

    void setScale(float next, Language nextLanguage) {
        if (scale == next && language == nextLanguage) return;

        if (!factory && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                            reinterpret_cast<IUnknown**>(factory.GetAddressOf())))) return;

        scale = next;
        language = nextLanguage;
        label = createFormat(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_WORD_WRAPPING_NO_WRAP);
        hint = createFormat(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_WORD_WRAPPING_WRAP);
    }

    DWRITE_TEXT_METRICS measure(const wchar_t* text, float width, IDWriteTextFormat* format) const {
        DWRITE_TEXT_METRICS metrics{};
        ComPtr<IDWriteTextLayout> layout;
        if (format && SUCCEEDED(factory->CreateTextLayout(text, static_cast<UINT32>(std::wcslen(text)),
                                             format, width, 200, layout.GetAddressOf()))) {
            layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            layout->GetMetrics(&metrics);
        }
        return metrics;
    }

private:
    ComPtr<IDWriteTextFormat> createFormat(DWRITE_FONT_WEIGHT weight,
                                          DWRITE_WORD_WRAPPING wrapping) const {
        ComPtr<IDWriteTextFormat> format;
        if (SUCCEEDED(factory->CreateTextFormat(imglable::fontFamily(language), nullptr, weight,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f * scale,
                imglable::localeName(language), &format))) {
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            format->SetWordWrapping(wrapping);
        }
        return format;
    }
};

struct ToolbarMetrics {
    struct Button {
        int left = 0;
        int width = 0;
        float textWidth = 0;
    };
    std::array<Button, std::size(kButtons)> buttons;
    int width = kWidth;
    int divider = 405;
    int modesLeft = 259;
    int modesRight = 485;
    int hintHeight = kHintHeight;
};

ToolbarMetrics measureToolbar(Language language) {
    ToolbarMetrics result;
    if (language == Language::SimplifiedChinese) {
        for (std::size_t i = 0; i < result.buttons.size(); ++i) {
            const auto& spec = kButtons[i];
            result.buttons[i] = {spec.left, spec.width, 13.0f * std::wcslen(spec.label.in(language))};
        }
        return result;
    }

    Typography typography;
    typography.setScale(1.0f, language);
    for (std::size_t i = 0; i < result.buttons.size(); ++i) {
        const auto text = kButtons[i].label.in(language);
        auto& button = result.buttons[i];
        button.textWidth = typography.measure(text, 500, typography.label.Get()).width;
        if (button.textWidth <= 0) button.textWidth = 10.0f * std::wcslen(text);
        button.width = static_cast<int>(std::ceil(button.textWidth)) + 38;
    }

    int left = 25;
    for (std::size_t i = 0; i < 7; ++i) {
        auto& button = result.buttons[i];
        button.left = left;
        left += button.width + 2;
        if (kButtons[i].action == Action::Add) {
            result.divider = left + 6;
            left += 14;
        }
    }
    result.width = left + 5;

    auto& blank = result.buttons[7];
    auto& reference = result.buttons[8];
    const int modesWidth = blank.width + reference.width + 14;
    result.modesLeft = std::min(result.buttons[4].left - 6, result.width - modesWidth);
    result.modesRight = result.modesLeft + modesWidth;
    blank.left = result.modesLeft + 6;
    reference.left = blank.left + blank.width + 2;

    for (auto hint : {strings::MissingNote, strings::SelectMismatch, strings::SelectReference,
                      strings::SelectModifyTarget, strings::CompleteReferenceGroup,
                      strings::SelectDelete, strings::SelectMoveTarget, strings::SelectMoveSource,
                      strings::SelectBlankAddTarget, strings::SelectReferenceAddTarget,
                      strings::SelectAddReference, strings::LabelLayoutProblem, strings::ComposeFailed,
                      strings::ClipboardFailed, strings::EditorFailed}) {
        const float height = typography.measure(hint.in(language), static_cast<float>(result.width - 44),
                                                typography.hint.Get()).height;
        result.hintHeight = std::max(result.hintHeight, static_cast<int>(std::ceil(height)) + 8);
    }
    return result;
}

const ToolbarMetrics& toolbarMetrics(Language language) {
    static const ToolbarMetrics chinese = measureToolbar(Language::SimplifiedChinese);
    if (language == Language::SimplifiedChinese) return chinese;
    static const ToolbarMetrics english = measureToolbar(Language::English);
    return english;
}

class Icon {
public:
    Icon(const Painter& paint, float left, float top, float size, UINT32 color)
        : paint_(paint), left_(left), top_(top), unit_(size / 24.0f), color_(color) {}

    void path(std::initializer_list<D2D1_POINT_2F> coordinates) const {
        auto first = coordinates.begin();
        for (auto next = first + 1; next != coordinates.end(); ++next) {
            paint_.line(point(*first), point(*next), color_, 1.45f);
            first = next;
        }
    }

    void rounded(float left, float top, float right, float bottom, float radius) const {
        const auto a = point({left, top});
        const auto b = point({right, bottom});
        paint_.outline(D2D1::RectF(a.x, a.y, b.x, b.y), radius, color_, 1.45f);
    }

    void dot(float x, float y) const {
        const auto center = point({x, y});
        paint_.dot(center.x, center.y, 0.85f, color_);
    }

private:
    D2D1_POINT_2F point(D2D1_POINT_2F coord) const {
        return D2D1::Point2F(left_ + unit_ * coord.x, top_ + unit_ * coord.y);
    }

    const Painter& paint_;
    float left_;
    float top_;
    float unit_;
    UINT32 color_;
};

void drawIcon(const Icon& icon, Action action) {
    switch (action) {
    case Action::Design:
        icon.rounded(2.5f, 4.5f, 21.5f, 19.5f, 1.7f);
        icon.path({{12, 8}, {12, 12.5f}});
        icon.dot(12, 16);
        break;
    case Action::Reference:
    case Action::ReferenceAdd:
        icon.rounded(2.5f, 3, 15.5f, 15.5f, 1.5f);
        icon.path({{18, 9}, {21, 9}, {21, 21}, {9.5f, 21}, {9.5f, 18}});
        break;
    case Action::Delete:
        icon.path({{3, 6}, {21, 6}});
        icon.path({{8, 6}, {8, 3}, {16, 3}, {16, 6}});
        icon.path({{5.5f, 6}, {7, 21}, {17, 21}, {18.5f, 6}});
        icon.path({{10, 10}, {10, 17}});
        icon.path({{14, 10}, {14, 17}});
        break;
    case Action::Move:
        icon.path({{12, 2.5f}, {12, 21.5f}});
        icon.path({{2.5f, 12}, {21.5f, 12}});
        icon.path({{8.5f, 6}, {12, 2.5f}, {15.5f, 6}});
        icon.path({{8.5f, 18}, {12, 21.5f}, {15.5f, 18}});
        icon.path({{6, 8.5f}, {2.5f, 12}, {6, 15.5f}});
        icon.path({{18, 8.5f}, {21.5f, 12}, {18, 15.5f}});
        break;
    case Action::Add:
    case Action::BlankAdd:
        icon.rounded(3, 3, 21, 21, 2);
        icon.path({{8, 12}, {16, 12}});
        icon.path({{12, 8}, {12, 16}});
        break;
    case Action::Undo:
        icon.path({{8, 5}, {3, 10}, {8, 15}});
        icon.path({{3, 10}, {14.5f, 10}, {18.5f, 11.5f}, {21, 15}, {21, 19}});
        break;
    case Action::Finish:
        icon.path({{4, 12}, {9.5f, 17.5f}, {20, 7}});
        break;
    default:
        break;
    }
}

Action toolAction(imglable::Tool tool) {
    switch (tool) {
    case imglable::Tool::Design: return Action::Design;
    case imglable::Tool::Reference: return Action::Reference;
    case imglable::Tool::Delete: return Action::Delete;
    case imglable::Tool::Move: return Action::Move;
    case imglable::Tool::Add: return Action::Add;
    }
    return Action::None;
}

}  // namespace

void Toolbar::layout(RECT monitor, RECT selection, float scale, bool adding, Language language) {
    const POINT lastOrigin{panel_.left, panel_.top};
    shifted_ = shifted_ && hasLayout_ && sameRect(monitor, monitor_) && sameRect(selection, selection_);

    monitor_ = monitor;
    selection_ = selection;
    adding_ = adding;
    language_ = language;
    const LONG monitorWidth = monitor.right - monitor.left;
    const LONG monitorHeight = monitor.bottom - monitor.top;
    hasLayout_ = monitorWidth > 0 && monitorHeight > 0;
    if (!hasLayout_) {
        panel_ = {};
        modes_ = {};
        hint_ = {};
        buttons_ = {};
        return;
    }

    const int hintTop = (adding ? kModesTop + kModesHeight : kBarHeight) + kHintGap;
    const auto& metrics = toolbarMetrics(language_);
    const int layoutHeight = hintTop + metrics.hintHeight;
    const auto safeScale = std::isfinite(scale) && scale > 0 ? scale : 1.0f;
    scale_ = std::min({safeScale, static_cast<float>(monitorWidth) / (metrics.width + 2 * kMargin),
                       static_cast<float>(monitorHeight) / (layoutHeight + 2 * kMargin)});
    const auto px = [this](int value) { return static_cast<LONG>(std::lround(value * scale_)); };
    const LONG width = px(metrics.width);
    const LONG height = px(layoutHeight);
    const LONG marginX = std::min(px(kMargin), (monitorWidth - width) / 2);
    const LONG marginY = std::min(px(kMargin), (monitorHeight - height) / 2);
    const LONG gap = px(kSelectionGap);

    const auto constrain = [&](LONG x, LONG y) {
        x = std::clamp(x, monitor.left + marginX, monitor.right - marginX - width);
        y = std::clamp(y, monitor.top + marginY, monitor.bottom - marginY - height);
        return RECT{x, y, x + width, y + height};
    };

    const auto centeredX = selection.left + ((selection.right - selection.left) - width) / 2;
    const auto alignedY = std::clamp(selection.top, monitor.top, monitor.bottom);
    const RECT candidates[] = {
        constrain(centeredX, selection.bottom + gap),
        constrain(centeredX, selection.top - gap - height),
        constrain(selection.right + gap, alignedY),
        constrain(selection.left - gap - width, alignedY),
    };

    RECT best = candidates[0];
    auto leastOverlap = std::numeric_limits<std::int64_t>::max();
    for (const auto candidate : candidates) {
        const auto area = overlap(candidate, selection);
        if (area < leastOverlap) {
            best = candidate;
            leastOverlap = area;
        }
    }

    const auto rect = [&](int left, int top, int right, int bottom) {
        return RECT{best.left + px(left), best.top + px(top), best.left + px(right), best.top + px(bottom)};
    };
    panel_ = rect(0, 0, metrics.width, kBarHeight);
    modes_ = adding ? rect(metrics.modesLeft, kModesTop, metrics.modesRight, kModesTop + kModesHeight) : RECT{};
    hint_ = rect(0, hintTop, metrics.width, layoutHeight);
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        const auto& button = metrics.buttons[i];
        if (kButtons[i].action == Action::BlankAdd || kButtons[i].action == Action::ReferenceAdd) {
            buttons_[i] = adding ? rect(button.left, kModesTop + 4, button.left + button.width,
                                        kModesTop + kModesHeight - 4) : RECT{};
        } else {
            buttons_[i] = rect(button.left, 6, button.left + button.width, kBarHeight - 6);
        }
    }

    if (shifted_) shift(lastOrigin.x - panel_.left, lastOrigin.y - panel_.top);
}

void Toolbar::translate(LONG dx, LONG dy) {
    OffsetRect(&panel_, dx, dy);
    OffsetRect(&hint_, dx, dy);
    if (adding_) OffsetRect(&modes_, dx, dy);
    for (auto& rect : buttons_) {
        if (rect.right > rect.left && rect.bottom > rect.top) OffsetRect(&rect, dx, dy);
    }
}

void Toolbar::shift(int dx, int dy) {
    if (!hasLayout_) return;
    const LONG moveX = std::clamp<LONG>(dx, monitor_.left - panel_.left, monitor_.right - panel_.right);
    const LONG moveY = std::clamp<LONG>(dy, monitor_.top - panel_.top, monitor_.bottom - hint_.bottom);
    translate(moveX, moveY);
    shifted_ = shifted_ || moveX != 0 || moveY != 0;
}

Action Toolbar::hit(POINT pt) const {
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        if (contains(buttons_[i], pt)) return kButtons[i].action;
    }
    if (contains(panel_, pt) || contains(modes_, pt) || contains(hint_, pt)) return Action::Panel;
    return Action::None;
}

RECT Toolbar::button(Action action) const {
    if (action == Action::Panel) return {panel_.left, panel_.top, panel_.right, hint_.bottom};
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        if (kButtons[i].action == action) return buttons_[i];
    }
    return {};
}

void Toolbar::draw(ID2D1RenderTarget* target, const imglable::Model& model, Action hover,
                   const std::wstring& hint, bool error) {
    if (!hasLayout_ || !target) return;

    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &brush))) return;

    static thread_local Typography typography;
    typography.setScale(scale_, language_);
    const auto& metrics = toolbarMetrics(language_);
    const Painter paint(target, brush.Get(), scale_);
    const auto panel = box(panel_);
    const auto status = box(hint_);

    target->PushAxisAlignedClip(box(monitor_), D2D1_ANTIALIAS_MODE_ALIASED);
    paint.surface(panel, 12.0f, 0xFFFFFF, 0xE3E2EE);
    if (adding_) paint.surface(box(modes_), 10.0f, 0xFFFFFF, 0xE3E2EE);
    paint.surface(status, 9.0f, error ? 0xFFF5F7 : 0xF9F8FF, error ? 0xF4CDD5 : 0xE6E2F8);

    const auto gripX = panel.left + 13.0f * scale_;
    const auto gripY = panel.top + 25.0f * scale_;
    for (int row = -1; row <= 1; ++row) {
        for (int column = -1; column <= 0; ++column) {
            paint.dot(gripX + (column * 4.0f + 2.0f) * scale_, gripY + row * 4.0f * scale_,
                      0.95f, hover == Action::Panel ? 0x6253C6 : 0xA9A5BC);
        }
    }
    const auto dividerX = panel.left + (metrics.divider - 0.5f) * scale_;
    paint.line(D2D1::Point2F(dividerX, panel.top + 12.0f * scale_),
               D2D1::Point2F(dividerX, panel.bottom - 12.0f * scale_), 0xE6E4EF, 1.0f);

    const auto selected = toolAction(model.tool());
    const auto selectedMode = model.addMode() == imglable::AddMode::Blank ? Action::BlankAdd : Action::ReferenceAdd;
    const auto canUndo = model.canUndo();
    const auto canFinish = model.canFinish();
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        const auto action = kButtons[i].action;
        const auto buttonRect = box(buttons_[i]);
        if (buttonRect.right <= buttonRect.left || buttonRect.bottom <= buttonRect.top) continue;

        const bool active = action == selected || action == selectedMode;
        const bool underPointer = action == hover;
        UINT32 color = 0x39364C;
        if (action == Action::Finish && canFinish) {
            paint.fill(buttonRect, 8.0f, underPointer ? 0x483CC7 : 0x574BD7);
            color = 0xFFFFFF;
        } else if (action == Action::Finish) {
            paint.fill(buttonRect, 8.0f, underPointer ? 0xE9E3FF : 0xF1EEFD);
            color = 0x6253AA;
        } else if (action == Action::Undo && !canUndo) {
            color = 0x9A96AA;
        } else if (active) {
            paint.fill(buttonRect, 8.0f, underPointer ? 0xE6E0FF : 0xEEEAFE);
            color = 0x4E3CBD;
        } else if (underPointer) {
            paint.fill(buttonRect, 8.0f, 0xF4F2FC);
        }

        const auto label = kButtons[i].label.in(language_);
        const auto length = static_cast<UINT32>(std::wcslen(label));
        const float contentWidth = (22.0f + metrics.buttons[i].textWidth) * scale_;
        const float iconLeft = (buttonRect.left + buttonRect.right - contentWidth) / 2.0f;
        const float iconTop = (buttonRect.top + buttonRect.bottom - 16.0f * scale_) / 2.0f;
        drawIcon(Icon(paint, iconLeft, iconTop, 16.0f * scale_, color), action);
        paint.text(label, length, typography.label.Get(),
                   D2D1::RectF(iconLeft + 22.0f * scale_, buttonRect.top, buttonRect.right, buttonRect.bottom),
                   color);
    }

    const auto statusColor = error ? 0xA52A43 : 0x584AB1;
    const auto iconTop = (status.top + status.bottom - 15.0f * scale_) / 2.0f;
    const Icon statusIcon(paint, status.left + 11.0f * scale_, iconTop, 15.0f * scale_, statusColor);
    statusIcon.rounded(2, 2, 22, 22, 6.0f);
    if (error) {
        statusIcon.path({{12, 6}, {12, 12.5f}});
        statusIcon.dot(12, 17);
    } else {
        statusIcon.dot(12, 7);
        statusIcon.path({{12, 10.5f}, {12, 17}});
    }
    const wchar_t* hintText = hint.empty() ? model.hint() : hint.c_str();
    paint.text(hintText, static_cast<UINT32>(std::wcslen(hintText)), typography.hint.Get(),
               D2D1::RectF(status.left + 34.0f * scale_, status.top, status.right - 10.0f * scale_, status.bottom),
               error ? 0x8A2639 : 0x4D426A);
    target->PopAxisAlignedClip();
}
