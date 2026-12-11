#include "paint.h"

#include "capture.h"
#include "model.h"

#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numeric>
#include <utility>

namespace {
using Microsoft::WRL::ComPtr;

struct ComApartment {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComApartment() {
        if (SUCCEEDED(result)) CoUninitialize();
    }
};

struct TextBlock {
    ComPtr<IDWriteTextLayout> layout;
    float width = 0;
    float height = 0;
    float shiftX = 0;
    float shiftY = 0;
};

struct Label {
    TextBlock number;
    TextBlock title;
    TextBlock note;
    TextBlock markerText;
    LONG width = 0;
    LONG height = 0;
    float badgeWidth = 0;
    float badgeHeight = 0;
    float headerHeight = 0;
    float scale = 1;
};

// Each cell stores local contrast rather than color. The summed-area table makes
// scoring a label the same cost regardless of the size of the label or the screenshot.
struct Background {
    int width = 0;
    int height = 0;
    int step = 1;
    int columns = 0;
    int rows = 0;
    std::vector<int> sums;

    bool matches(imglable::Size size) const {
        return !sums.empty() && width == size.width && height == size.height;
    }
    double prefix(LONG x, LONG y) const {
        const int column = std::min(static_cast<int>(x / step), columns - 1);
        const int row = std::min(static_cast<int>(y / step), rows - 1);
        const double fractionX = static_cast<double>(x - column * step) / step;
        const double fractionY = static_cast<double>(y - row * step) / step;
        const auto index = static_cast<std::size_t>(row) * (columns + 1) + column;
        const double top = sums[index] + (sums[index + 1] - sums[index]) * fractionX;
        const auto next = index + columns + 1;
        const double bottom = sums[next] + (sums[next + 1] - sums[next]) * fractionX;
        return top + (bottom - top) * fractionY;
    }
    double density(const RECT& rect) const {
        const LONG margin = std::min(4, step / 2);
        const LONG left = std::max(0L, rect.left - margin);
        const LONG top = std::max(0L, rect.top - margin);
        const LONG right = std::min(static_cast<LONG>(width), rect.right + margin);
        const LONG bottom = std::min(static_cast<LONG>(height), rect.bottom + margin);
        const double sum = prefix(right, bottom) - prefix(left, bottom) -
                           prefix(right, top) + prefix(left, top);
        const double area = static_cast<double>(right - left) * (bottom - top);
        return std::max(0.0, sum) * step * step / (255 * area);
    }
};

int contrast(std::uint32_t first, std::uint32_t second) {
    const int blue = std::abs(static_cast<int>(first & 255) - static_cast<int>(second & 255));
    const int green = std::abs(static_cast<int>((first >> 8) & 255) -
                               static_cast<int>((second >> 8) & 255));
    const int red = std::abs(static_cast<int>((first >> 16) & 255) -
                             static_cast<int>((second >> 16) & 255));
    return std::max({blue, green, red});
}

Background sampleBackground(const Frame& frame, RECT region) {
    if (region.left < 0 || region.top < 0 || region.right > frame.width ||
        region.bottom > frame.height || region.left >= region.right || region.top >= region.bottom ||
        static_cast<std::uint64_t>(frame.width) * frame.height != frame.pixels.size()) {
        return {};
    }
    Background result;
    result.width = region.right - region.left;
    result.height = region.bottom - region.top;
    const double pixels = static_cast<double>(result.width) * result.height;
    const int step = std::max(6, static_cast<int>(std::ceil(std::sqrt(pixels / 48000))));
    result.step = step;
    result.columns = 1 + (result.width - 1) / step;
    result.rows = 1 + (result.height - 1) / step;
    const auto stride = static_cast<std::size_t>(result.columns) + 1;
    result.sums.resize(stride * (static_cast<std::size_t>(result.rows) + 1));
    const int sample = std::max(1, step / 6);
    for (int row = 0; row < result.rows; ++row) {
        const int top = region.top + row * step;
        const int bottom = std::min(static_cast<int>(region.bottom), top + step);
        int lineTotal = 0;
        for (int column = 0; column < result.columns; ++column) {
            const int left = region.left + column * step;
            const int right = std::min(static_cast<int>(region.right), left + step);
            int edge = 0;
            int count = 0;
            for (int y = top; y < bottom; y += sample) {
                const int nextY = std::min(y + sample, static_cast<int>(region.bottom) - 1);
                const auto* line = frame.pixels.data() + static_cast<std::size_t>(frame.width) * y;
                const auto* next = frame.pixels.data() + static_cast<std::size_t>(frame.width) * nextY;
                for (int x = left; x < right; x += sample) {
                    const int nextX = std::min(x + sample, static_cast<int>(region.right) - 1);
                    const auto pixel = line[x];
                    const int edgeX = contrast(pixel, line[nextX]);
                    const int edgeY = contrast(pixel, next[x]);
                    // Ignore small color shifts and prioritize the contours of UI text and icons.
                    edge += std::max(0, std::max(edgeX, edgeY) - 16);
                    ++count;
                }
            }
            lineTotal += (edge + count / 2) / count;
            const auto index = static_cast<std::size_t>(row) * stride + column + 1;
            result.sums[index + stride] = result.sums[index] + lineTotal;
        }
    }
    return result;
}

TextBlock measure(IDWriteFactory* factory, const std::wstring& text, float size,
                  DWRITE_FONT_WEIGHT weight, float width, float height, bool wrap,
                  imglable::Language language) {
    if (width <= 0 || text.size() > std::numeric_limits<UINT32>::max()) return {};

    ComPtr<IDWriteTextFormat> format;
    if (FAILED(factory->CreateTextFormat(imglable::fontFamily(language), nullptr, weight,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         size, imglable::localeName(language), format.GetAddressOf())) ||
        FAILED(format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_EMERGENCY_BREAK
                                             : DWRITE_WORD_WRAPPING_NO_WRAP))) {
        return {};
    }

    TextBlock block;
    DWRITE_TEXT_METRICS metrics{};
    DWRITE_OVERHANG_METRICS ink{};
    if (FAILED(factory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()),
                                         format.Get(), width, height, block.layout.GetAddressOf())) ||
        FAILED(block.layout->GetMetrics(&metrics)) ||
        FAILED(block.layout->GetOverhangMetrics(&ink))) {
        return {};
    }

    // Font advances and visible ink can extend to different pixel bounds.
    block.shiftX = std::max(0.0f, ink.left);
    block.shiftY = std::max(0.0f, ink.top);
    block.width = std::ceil(std::max(metrics.width, width + ink.right) + block.shiftX);
    block.height = std::ceil(std::max(metrics.height, height + ink.bottom) + block.shiftY);
    return block;
}

Label measureLabel(IDWriteFactory* factory, const imglable::Annotation& annotation,
                   LONG width, LONG height, float scale, bool includeNote, imglable::Language language) {
    Label label;
    label.scale = scale;
    const float padX = 8 * scale;
    const float padY = 5 * scale;
    const float headerGap = 7 * scale;
    const float noteGap = 3 * scale;
    const float contentWidth = static_cast<float>(width) - 2 * padX;
    const float contentHeight = static_cast<float>(height) - 2 * padY;
    if (contentWidth <= 0 || contentHeight <= 0) return {};

    label.number = measure(factory, std::to_wstring(annotation.number), 13 * scale,
                           DWRITE_FONT_WEIGHT_BOLD, contentWidth, contentHeight, false, language);
    if (!label.number.layout) return {};
    label.badgeWidth = std::max(21 * scale, label.number.width + 8 * scale);
    label.badgeHeight = std::max(21 * scale, label.number.height + 2 * scale);
    label.title = measure(factory, imglable::roleLabel(annotation.role, language), 15 * scale,
                          DWRITE_FONT_WEIGHT_SEMI_BOLD, contentWidth - label.badgeWidth - headerGap,
                          contentHeight, true, language);
    if (!label.title.layout) return {};
    label.headerHeight = std::max(label.badgeHeight, label.title.height);
    float desiredWidth = label.badgeWidth + headerGap + label.title.width;
    float desiredHeight = label.headerHeight;

    if (includeNote && !annotation.note.empty()) {
        label.note = measure(factory, annotation.note, 14 * scale, DWRITE_FONT_WEIGHT_NORMAL,
                             contentWidth, contentHeight, true, language);
        if (!label.note.layout) return {};
        desiredWidth = std::max(desiredWidth, label.note.width);
        desiredHeight += noteGap + label.note.height;
    }
    const float boxWidth = std::ceil(desiredWidth + 2 * padX);
    const float boxHeight = std::ceil(desiredHeight + 2 * padY);
    if (boxWidth > static_cast<float>(width) || boxHeight > static_cast<float>(height)) return {};
    label.width = static_cast<LONG>(boxWidth);
    label.height = static_cast<LONG>(boxHeight);
    return label;
}

LONG rectWidth(const RECT& rect) { return rect.right - rect.left; }
LONG rectHeight(const RECT& rect) { return rect.bottom - rect.top; }

RECT asRect(const imglable::Rect& rect) {
    return RECT{rect.left, rect.top, rect.right, rect.bottom};
}

std::int64_t overlap(const RECT& first, const RECT& second) {
    return static_cast<std::int64_t>(
               std::max(0L, std::min(first.right, second.right) - std::max(first.left, second.left))) *
           std::max(0L, std::min(first.bottom, second.bottom) - std::max(first.top, second.top));
}

LONG distance(const RECT& first, const RECT& second) {
    return std::max({0L, first.left - second.right, second.left - first.right}) +
           std::max({0L, first.top - second.bottom, second.top - first.bottom});
}

RECT fitRect(LONG x, LONG y, LONG width, LONG height, imglable::Size selection) {
    x = std::clamp(x, 0L, static_cast<LONG>(selection.width) - width);
    y = std::clamp(y, 0L, static_cast<LONG>(selection.height) - height);
    return RECT{x, y, x + width, y + height};
}

RECT placeLabel(const Label& label, std::size_t index, const imglable::Model& model,
                const std::vector<RECT>& placed, LONG gap, const Background& background) {
    const auto& annotations = model.annotations();
    const auto& annotation = annotations[index];
    const auto selection = model.selection();
    if (annotation.labelPosition) {
        return fitRect(annotation.labelPosition->x, annotation.labelPosition->y,
                       label.width, label.height, selection);
    }

    const RECT box = asRect(annotation.box);
    const bool hasBackground = background.matches(selection);
    RECT best{};
    std::int64_t bestOverlap = std::numeric_limits<std::int64_t>::max();
    double bestFrameCoverage = std::numeric_limits<double>::infinity();
    double bestCost = std::numeric_limits<double>::infinity();
    auto consider = [&](LONG x, LONG y) {
        const RECT candidate = fitRect(x, y, label.width, label.height, selection);
        const double travel = 4 * distance(candidate, box);
        if (bestOverlap == 0 && bestFrameCoverage == 0 && travel > bestCost) return;
        std::int64_t collision = 0;
        for (const RECT& previous : placed) collision += overlap(candidate, previous);
        if (collision > bestOverlap) return;

        double frameCoverage = 0;
        for (const auto& other : annotations) {
            const auto hidden = overlap(candidate, asRect(other.box));
            if (hidden) {
                frameCoverage += static_cast<double>(hidden) / other.box.width() / other.box.height();
            }
        }
        if (collision == bestOverlap && frameCoverage > bestFrameCoverage) return;

        const double cost = travel + (hasBackground ? 1250 * background.density(candidate) : 0);
        if (collision < bestOverlap || frameCoverage < bestFrameCoverage || cost < bestCost) {
            best = candidate;
            bestOverlap = collision;
            bestFrameCoverage = frameCoverage;
            bestCost = cost;
        }
    };

    const LONG nearX[] = {box.left, box.right - label.width,
                         box.left + (rectWidth(box) - label.width) / 2};
    const LONG nearY[] = {box.top, box.bottom - label.height,
                         box.top + (rectHeight(box) - label.height) / 2};
    for (LONG x : nearX) consider(x, box.top - label.height - gap);
    for (LONG x : nearX) consider(x, box.bottom + gap);
    for (LONG y : nearY) {
        consider(box.left - label.width - gap, y);
        consider(box.right + gap, y);
    }
    if (bestOverlap == 0 && bestFrameCoverage == 0 && bestCost <= 4 * gap) return best;

    if (hasBackground) {
        // Allow a short slide alongside an edge to avoid neighboring captions or icons.
        const LONG slideX = std::max(6 * gap, std::max(rectWidth(box), label.width) / 2);
        const LONG slideY = std::max(6 * gap, std::max(rectHeight(box), label.height) / 2);
        for (LONG offset : {-slideX, -slideX / 2, -3 * gap, 3 * gap, slideX / 2, slideX}) {
            for (LONG x : nearX) {
                consider(x + offset, box.top - label.height - gap);
                consider(x + offset, box.bottom + gap);
            }
        }
        for (LONG offset : {-slideY, -slideY / 2, -3 * gap, 3 * gap, slideY / 2, slideY}) {
            for (LONG y : nearY) {
                consider(box.left - label.width - gap, y + offset);
                consider(box.right + gap, y + offset);
            }
        }
    }

    for (const auto& other : annotations) {
        const RECT bounds = asRect(other.box);
        for (LONG x : nearX) {
            consider(x, bounds.top - label.height - gap);
            consider(x, bounds.bottom + gap);
        }
        for (LONG y : nearY) {
            consider(bounds.left - label.width - gap, y);
            consider(bounds.right + gap, y);
        }
    }
    if (bestOverlap == 0 && bestFrameCoverage == 0) return best;

    // If the neighboring positions are occupied, free space can start along any existing
    // card edge. Check the edge coordinates together so a narrow opening is still usable.
    std::vector<LONG> columns{0, static_cast<LONG>(selection.width) - label.width, nearX[0], nearX[1]};
    std::vector<LONG> rows{0, static_cast<LONG>(selection.height) - label.height, nearY[0], nearY[1]};
    for (const RECT& previous : placed) {
        if (rectWidth(previous) == 0) continue;
        columns.push_back(previous.left - label.width);
        columns.push_back(previous.right);
        rows.push_back(previous.top - label.height);
        rows.push_back(previous.bottom);
    }
    for (const auto& other : annotations) {
        columns.push_back(other.box.left - label.width - gap);
        columns.push_back(other.box.right + gap);
        rows.push_back(other.box.top - label.height - gap);
        rows.push_back(other.box.bottom + gap);
        columns.push_back(other.box.left - label.width);
        columns.push_back(other.box.right);
        rows.push_back(other.box.top - label.height);
        rows.push_back(other.box.bottom);
    }
    std::sort(columns.begin(), columns.end());
    columns.erase(std::unique(columns.begin(), columns.end()), columns.end());
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    for (LONG x : columns) {
        for (LONG y : rows) consider(x, y);
    }
    return best;
}

struct Arrangement {
    std::vector<RECT> labels;
    std::size_t conflicts = 0;
    double frameCoverage = 0;
};

Arrangement arrange(const imglable::Model& model, const std::vector<Label>& text, LONG gap,
                    const Background& background) {
    const auto& annotations = model.annotations();
    Arrangement result{std::vector<RECT>(annotations.size())};
    std::vector<std::size_t> order(annotations.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    // User-selected positions are fixed obstacles. Place larger automatic labels first to
    // leave the more flexible short labels available for narrow spaces.
    std::stable_sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
        const bool leftPinned = annotations[left].labelPosition.has_value();
        const bool rightPinned = annotations[right].labelPosition.has_value();
        if (leftPinned != rightPinned) return leftPinned;
        const auto& a = text[left];
        const auto& b = text[right];
        return static_cast<std::int64_t>(a.width) * a.height >
               static_cast<std::int64_t>(b.width) * b.height;
    });
    for (const auto index : order) {
        const auto& content = text[index];
        if (!content.width) continue;
        const auto card = placeLabel(content, index, model, result.labels, gap, background);
        for (const RECT& previous : result.labels) result.conflicts += overlap(card, previous) > 0;
        if (!annotations[index].labelPosition) {
            for (const auto& other : annotations) {
                const auto hidden = overlap(card, asRect(other.box));
                if (hidden) {
                    result.frameCoverage += static_cast<double>(hidden) / other.box.width() /
                                            other.box.height();
                }
            }
        }
        result.labels[index] = card;
    }
    return result;
}

bool isAddReference(const std::vector<imglable::Annotation>& annotations, std::size_t index) {
    return annotations[index].role == imglable::Role::Reference && index + 1 < annotations.size() &&
           annotations[index + 1].role == imglable::Role::AddTarget &&
           annotations[index + 1].number == annotations[index].number;
}

RECT placeMarker(const imglable::Model& model, std::size_t index, LONG width, LONG height,
                 LONG gap, const std::vector<RECT>& labels, const std::vector<RECT>& markers,
                 const Background& background) {
    const auto size = model.selection();
    if (width > size.width || height > size.height) return {};
    const auto& annotations = model.annotations();
    const auto box = asRect(annotations[index].box);
    RECT best{};
    double cost = std::numeric_limits<double>::infinity();
    auto consider = [&](LONG x, LONG y) {
        const auto candidate = fitRect(x, y, width, height, size);
        if (std::any_of(labels.begin(), labels.end(), [&](const auto& label) {
                return overlap(candidate, label) > 0;
            }) ||
            std::any_of(markers.begin(), markers.end(), [&](const auto& marker) {
                return overlap(candidate, marker) > 0;
            }) ||
            std::any_of(annotations.begin(), annotations.end(), [&](const auto& item) {
                return overlap(candidate, asRect(item.box)) > 0;
            })) {
            return;
        }
        const double score = distance(candidate, box) + 0.02 * distance(candidate, labels[index]) +
                             (background.matches(size) ? 500 * background.density(candidate) : 0);
        if (score < cost) {
            best = candidate;
            cost = score;
        }
    };
    for (LONG x : {box.left, box.right - width}) {
        consider(x, box.top - height - gap);
        consider(x, box.bottom + gap);
    }
    for (LONG y : {box.top, box.bottom - height}) {
        consider(box.left - width - gap, y);
        consider(box.right + gap, y);
    }
    return best;
}

unsigned int accentFor(const std::vector<imglable::Annotation>& annotations, std::size_t index) {
    using imglable::Role;
    switch (annotations[index].role) {
        case Role::Design: return 0x5A4FCA;
        case Role::Reference: return isAddReference(annotations, index) ? 0xA24A17 : 0x087569;
        case Role::Modify: return 0x087569;
        case Role::Delete: return 0xB33050;
        case Role::MoveSource:
        case Role::MoveTarget: return 0x2263AC;
        case Role::AddTarget: return 0xA24A17;
    }
    return 0x5A4FCA;
}

bool createDash(ID2D1Factory* factory, float stroke, float scale, ID2D1StrokeStyle** style) {
    const FLOAT dashes[] = {5.0f * scale / stroke, 3.5f * scale / stroke};
    const auto properties =
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                    D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10,
                                    D2D1_DASH_STYLE_CUSTOM, 0);
    return SUCCEEDED(factory->CreateStrokeStyle(properties, dashes, 2, style));
}

void fillRounded(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush, D2D1_COLOR_F color,
                 const D2D1_ROUNDED_RECT& rect) {
    brush->SetColor(color);
    target->FillRoundedRectangle(rect, brush);
}

void drawTextBlock(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush, D2D1_COLOR_F color,
                   float x, float y, const TextBlock& text) {
    brush->SetColor(color);
    target->DrawTextLayout(D2D1::Point2F(x + text.shiftX, y + text.shiftY), text.layout.Get(),
                           brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
}

bool copyPixels(IWICBitmap* bitmap, Frame& frame, DWORD mode) {
    const WICRect rect{0, 0, frame.width, frame.height};
    ComPtr<IWICBitmapLock> lock;
    if (FAILED(bitmap->Lock(&rect, mode, lock.GetAddressOf()))) return false;

    UINT stride = 0;
    UINT length = 0;
    BYTE* bytes = nullptr;
    const auto width = static_cast<std::size_t>(frame.width);
    const auto height = static_cast<std::size_t>(frame.height);
    const auto rowBytes = width * sizeof(std::uint32_t);
    if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&length, &bytes)) ||
        !bytes || stride < rowBytes || stride * (height - 1) + rowBytes > length) {
        return false;
    }
    for (std::size_t y = 0; y < height; ++y) {
        auto* frameRow = frame.pixels.data() + y * width;
        auto* bitmapRow = bytes + y * stride;
        if (mode == WICBitmapLockWrite) {
            std::memcpy(bitmapRow, frameRow, rowBytes);
        } else {
            std::memcpy(frameRow, bitmapRow, rowBytes);
        }
    }
    return true;
}
}  // namespace

struct Painter::State {
    ComPtr<IDWriteFactory> write;
    std::vector<Label> text;
    std::vector<RECT> labels;
    std::vector<RECT> markers;
    Background background;
    float scale = 1;
};

Painter::Painter() : state_(std::make_unique<State>()) {}
Painter::~Painter() = default;

void Painter::setBackground(const Frame& frame, RECT selection) {
    state_->background = sampleBackground(frame, selection);
}

const std::vector<RECT>& Painter::labels() const { return state_->labels; }
const std::vector<RECT>& Painter::markers() const { return state_->markers; }

bool Painter::layout(const imglable::Model& model, float scale) {
    auto& state = *state_;
    const auto& annotations = model.annotations();
    const auto selection = model.selection();
    const auto language = model.annotationLanguage();
    state.scale = std::isfinite(scale) ? std::clamp(scale, 0.75f, 4.0f) : 1.0f;
    state.text.clear();
    state.labels.assign(annotations.size(), RECT{});
    state.markers.assign(annotations.size(), RECT{});
    if (selection.width <= 0 || selection.height <= 0) return false;
    if (annotations.empty()) return true;
    if (!state.write &&
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(state.write.GetAddressOf())))) {
        return false;
    }

    bool complete = true;
    for (const auto& annotation : annotations) {
        Label content;
        for (float textScale : {state.scale, std::max(0.82f, state.scale * 0.86f)}) {
            if (textScale > state.scale) continue;
            const LONG width =
                std::min(static_cast<LONG>(selection.width), static_cast<LONG>(350 * textScale));
            content = measureLabel(state.write.Get(), annotation, width, selection.height,
                                   textScale, true, language);
            if (!content.width && width < selection.width) {
                content = measureLabel(state.write.Get(), annotation, selection.width,
                                       selection.height, textScale, true, language);
            }
            if (content.width) break;
        }
        if (!content.width) {
            complete = false;
            // Leave a hit target for editing when only the supplemental text is too large.
            content = measureLabel(state.write.Get(), annotation, selection.width, selection.height,
                                   std::min(state.scale, 0.82f), false, language);
        }
        state.text.push_back(std::move(content));
    }

    const auto gap = static_cast<LONG>(std::ceil(4 * state.scale));
    auto placement = arrange(model, state.text, gap, state.background);
    // A dense selection can consume the only free opening before all cards are placed.
    // Retry automatic cards at a smaller readable scale if their first positions hide content.
    for (float factor : {0.86f, 0.74f}) {
        if (placement.conflicts == 0 && placement.frameCoverage == 0) break;
        const float compactScale = std::max(0.82f, state.scale * factor);
        auto compact = state.text;
        bool resized = false;
        for (std::size_t i = 0; i < annotations.size(); ++i) {
            if (annotations[i].labelPosition || compactScale >= compact[i].scale) continue;
            const LONG width =
                std::min(static_cast<LONG>(selection.width), static_cast<LONG>(350 * compactScale));
            auto smaller = measureLabel(state.write.Get(), annotations[i], width,
                                        selection.height, compactScale, true, language);
            if (smaller.width) {
                compact[i] = std::move(smaller);
                resized = true;
            }
        }
        if (!resized) continue;
        auto candidate = arrange(model, compact, gap, state.background);
        if (candidate.conflicts < placement.conflicts ||
            (candidate.conflicts == placement.conflicts &&
             candidate.frameCoverage < placement.frameCoverage)) {
            placement = std::move(candidate);
            state.text = std::move(compact);
        }
    }
    state.labels = std::move(placement.labels);
    for (std::size_t i = 0; i < annotations.size(); ++i) {
        auto& label = state.text[i];
        if (!label.width || distance(asRect(annotations[i].box), state.labels[i]) <= gap * 2) {
            continue;
        }
        const bool source = isAddReference(annotations, i);
        const bool target = annotations[i].role == imglable::Role::AddTarget && i > 0 &&
                            isAddReference(annotations, i - 1);
        if (source || target) {
            const auto marker = source ? imglable::strings::ReferenceMarker : imglable::strings::Add;
            const auto text = std::to_wstring(annotations[i].number) + L" " + marker.in(language);
            label.markerText = measure(state.write.Get(), text, 13 * label.scale,
                                       DWRITE_FONT_WEIGHT_BOLD, static_cast<float>(selection.width),
                                       static_cast<float>(selection.height), false, language);
        }
        const auto& text = label.markerText.layout ? label.markerText : label.number;
        const auto width = static_cast<LONG>(std::ceil(std::max(label.badgeWidth, text.width + 8 * label.scale)));
        const auto height = static_cast<LONG>(std::ceil(label.badgeHeight));
        state.markers[i] = placeMarker(model, i, width, height, std::max(1L, gap / 2),
                                       state.labels, state.markers, state.background);
    }
    return complete && placement.conflicts == 0;
}

void Painter::draw(ID2D1RenderTarget* target, const imglable::Model& model) {
    drawAnnotations(target, model);
}

bool Painter::drawAnnotations(ID2D1RenderTarget* target, const imglable::Model& model) {
    const auto& annotations = model.annotations();
    if (annotations.empty()) return true;
    const auto& state = *state_;
    if (state.text.size() != annotations.size() || !target) return false;

    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush.GetAddressOf()))) {
        return false;
    }
    const float scale = state.scale;
    const float halo = 3.4f * scale;
    const float stroke = 1.65f * scale;
    ComPtr<ID2D1StrokeStyle> haloDash;
    ComPtr<ID2D1StrokeStyle> coreDash;
    if (std::any_of(annotations.begin(), annotations.end(),
                    [](const auto& a) { return imglable::isDashed(a.role); })) {
        ComPtr<ID2D1Factory> factory;
        target->GetFactory(factory.GetAddressOf());
        if (!createDash(factory.Get(), halo, scale, haloDash.GetAddressOf()) ||
            !createDash(factory.Get(), stroke, scale, coreDash.GetAddressOf())) {
            return false;
        }
    }

    const auto selection = model.selection();
    const auto previousAntialias = target->GetAntialiasMode();
    const auto previousTextAntialias = target->GetTextAntialiasMode();
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->PushAxisAlignedClip(D2D1::RectF(0, 0, static_cast<float>(selection.width),
                                            static_cast<float>(selection.height)),
                                D2D1_ANTIALIAS_MODE_ALIASED);
    const auto white = D2D1::ColorF(0xFFFFFF);
    const auto dark = D2D1::ColorF(0x191F31);

    for (std::size_t i = 0; i < annotations.size(); ++i) {
        const auto& annotation = annotations[i];
        const auto box = annotation.box;
        const float insetX = std::min(halo / 2, (box.width() - 1) / 2.0f);
        const float insetY = std::min(halo / 2, (box.height() - 1) / 2.0f);
        const auto rect = D2D1::RectF(box.left + insetX, box.top + insetY,
                                      box.right - insetX, box.bottom - insetY);
        const auto round = D2D1::RoundedRect(rect, 3 * scale, 3 * scale);
        const bool dashed = imglable::isDashed(annotation.role);
        brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.95f));
        target->DrawRoundedRectangle(round, brush.Get(), halo, dashed ? haloDash.Get() : nullptr);
        brush->SetColor(D2D1::ColorF(accentFor(annotations, i)));
        target->DrawRoundedRectangle(round, brush.Get(), stroke, dashed ? coreDash.Get() : nullptr);
    }

    for (std::size_t i = 0; i < annotations.size(); ++i) {
        const auto& mark = state.markers[i];
        if (rectWidth(mark) == 0) continue;
        const auto& label = state.text[i];
        // A detached label keeps the matching number on its frame for grayscale screenshots.
        const auto& text = label.markerText.layout ? label.markerText : label.number;
        const auto accent = D2D1::ColorF(accentFor(annotations, i));
        const auto bounds = D2D1::RectF(static_cast<float>(mark.left), static_cast<float>(mark.top),
                                        static_cast<float>(mark.right), static_cast<float>(mark.bottom));
        const auto rounded = D2D1::RoundedRect(bounds, 4 * label.scale, 4 * label.scale);
        fillRounded(target, brush.Get(), accent, rounded);
        const auto border = D2D1::RectF(bounds.left + 0.5f, bounds.top + 0.5f,
                                        bounds.right - 0.5f, bounds.bottom - 0.5f);
        brush->SetColor(white);
        target->DrawRoundedRectangle(D2D1::RoundedRect(border, 3.5f * label.scale, 3.5f * label.scale),
                                      brush.Get(), 1);
        drawTextBlock(target, brush.Get(), white, mark.left + (rectWidth(mark) - text.width) / 2,
                      mark.top + (rectHeight(mark) - text.height) / 2, text);
    }

    for (std::size_t i = 0; i < annotations.size(); ++i) {
        const auto& label = state.text[i];
        if (!label.width) continue;
        const RECT rect = state.labels[i];
        const float left = static_cast<float>(rect.left);
        const float top = static_cast<float>(rect.top);
        const float fontScale = label.scale;
        const float padX = 8 * fontScale;
        const float padY = 5 * fontScale;
        const auto bounds = D2D1::RectF(left, top, static_cast<float>(rect.right),
                                        static_cast<float>(rect.bottom));
        fillRounded(target, brush.Get(), dark, D2D1::RoundedRect(bounds, 6 * fontScale, 6 * fontScale));
        const auto border = D2D1::RectF(left + 0.5f, top + 0.5f, bounds.right - 0.5f, bounds.bottom - 0.5f);
        brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.75f));
        target->DrawRoundedRectangle(D2D1::RoundedRect(border, 5.5f * fontScale, 5.5f * fontScale),
                                      brush.Get(), 1);

        const float badgeX = left + padX;
        const float badgeY = top + padY + (label.headerHeight - label.badgeHeight) / 2;
        const auto badge = D2D1::RectF(badgeX, badgeY, badgeX + label.badgeWidth, badgeY + label.badgeHeight);
        const auto accent = D2D1::ColorF(accentFor(annotations, i));
        fillRounded(target, brush.Get(), accent, D2D1::RoundedRect(badge, 4 * fontScale, 4 * fontScale));
        drawTextBlock(target, brush.Get(), white, badgeX + (label.badgeWidth - label.number.width) / 2,
                      badgeY + (label.badgeHeight - label.number.height) / 2, label.number);
        drawTextBlock(target, brush.Get(), white, badge.right + 7 * fontScale,
                      top + padY + (label.headerHeight - label.title.height) / 2, label.title);
        if (label.note.layout) {
            drawTextBlock(target, brush.Get(), D2D1::ColorF(0xE5EBF5), left + padX,
                          top + padY + label.headerHeight + 3 * fontScale, label.note);
        }
    }
    target->PopAxisAlignedClip();
    target->SetAntialiasMode(previousAntialias);
    target->SetTextAntialiasMode(previousTextAntialias);
    return true;
}

bool Painter::compose(Frame& cropped, const imglable::Model& model) {
    const auto selection = model.selection();
    if (cropped.width <= 0 || cropped.height <= 0 || cropped.width != selection.width ||
        cropped.height != selection.height) {
        return false;
    }
    const auto count = static_cast<std::uint64_t>(cropped.width) * cropped.height;
    if (count != cropped.pixels.size() || count > std::numeric_limits<UINT>::max() / 4) return false;
    if (!layout(model, state_->scale)) return false;
    if (model.annotations().empty()) return true;

    const ComApartment apartment;
    if (FAILED(apartment.result) && apartment.result != RPC_E_CHANGED_MODE) return false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1RenderTarget> target;
    const auto properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.GetAddressOf()))) ||
        FAILED(wic->CreateBitmap(cropped.width, cropped.height, GUID_WICPixelFormat32bppPBGRA,
                                 WICBitmapCacheOnLoad, bitmap.GetAddressOf())) ||
        !copyPixels(bitmap.Get(), cropped, WICBitmapLockWrite) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) ||
        FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), properties, target.GetAddressOf()))) {
        return false;
    }

    target->BeginDraw();
    const bool drawn = drawAnnotations(target.Get(), model);
    const HRESULT result = target->EndDraw();
    target.Reset();
    return drawn && SUCCEEDED(result) && copyPixels(bitmap.Get(), cropped, WICBitmapLockRead);
}
