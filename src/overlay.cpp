#include "overlay.h"

#include "capture.h"
#include "model.h"
#include "paint.h"
#include "toolbar.h"

#include <d2d1.h>
#include <imm.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
using imglable::AddMode;
using imglable::Language;
using imglable::Model;
using imglable::Tool;
namespace strings = imglable::strings;

constexpr wchar_t ClassName[] = L"ImgLabel.Overlay";
constexpr UINT CommitEditor = WM_APP + 209;

int Width(RECT rect) { return rect.right - rect.left; }
int Height(RECT rect) { return rect.bottom - rect.top; }

D2D1_RECT_F FloatRect(RECT rect) {
    return D2D1::RectF(static_cast<float>(rect.left), static_cast<float>(rect.top),
                       static_cast<float>(rect.right), static_cast<float>(rect.bottom));
}

RECT BoundsBetween(POINT first, POINT last, RECT limits) {
    last.x = std::clamp(last.x, limits.left, limits.right);
    last.y = std::clamp(last.y, limits.top, limits.bottom);
    return {std::min(first.x, last.x), std::min(first.y, last.y),
            std::max(first.x, last.x), std::max(first.y, last.y)};
}

bool IsEscape(HWND window, WPARAM key) {
    return key == VK_ESCAPE || (key == VK_PROCESSKEY && ImmGetVirtualKey(window) == VK_ESCAPE);
}

struct Monitor {
    RECT area;
    UINT dpi;
};

class Overlay {
public:
    Overlay(Frame frame, RECT desktop, HWND previous, Language uiLanguage, Language annotationLanguage)
        : frame_(std::move(frame)), desktop_(desktop), previous_(previous),
          uiLanguage_(uiLanguage), annotationLanguage_(annotationLanguage),
          testProfile_(GetEnvironmentVariableW(L"IMGLABEL_TEST_PROFILE", nullptr, 0) > 1) {}

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    HWND window() const { return window_; }
    void close();

private:
    enum class Gesture { None, Selection, Box, Label, Toolbar, Button };

    struct Drag {
        Gesture gesture = Gesture::None;
        POINT first{};
        POINT last{};
        std::size_t label = 0;
        RECT originalLabel{};
        Action action = Action::None;
    };

    struct Tile {
        RECT area;
        ComPtr<ID2D1Bitmap> bitmap;
    };

    RECT clientArea() const { return {0, 0, frame_.width, frame_.height}; }
    Monitor monitorAt(POINT point) const;
    void repaint() const { InvalidateRect(window_, nullptr, FALSE); }

    void leftDown(POINT point, bool doubleClick);
    void leftUp(POINT point);
    void mouseMove(POINT point);
    void clearDrag();
    void updateCursor() const;
    void select(RECT area, POINT start, POINT end);
    void addBox(RECT area);
    std::optional<std::size_t> labelAt(POINT point) const;
    RECT labelPreview(const Drag& drag, POINT end) const;
    void perform(Action action);
    void updateLayout();
    void finish();

    void openEditor(std::size_t index);
    RECT editorArea(RECT anchor, Monitor monitor) const;
    void commitEdit(bool focusOverlay);

    bool createTarget(HDC dc);
    bool createTiles();
    void resetTarget();
    bool render(HDC dc);
    void paint();
    LRESULT dispatch(UINT message, WPARAM wParam, LPARAM lParam);

    Frame frame_;
    RECT desktop_;
    HWND previous_ = nullptr;
    Language uiLanguage_;
    Language annotationLanguage_;
    bool testProfile_ = false;
    HWND window_ = nullptr;
    RECT selection_{};
    Monitor toolbarMonitor_{};
    float selectionScale_ = 1.0f;
    bool adding_ = false;
    bool labelsFit_ = true;
    bool trackingMouse_ = false;
    Drag drag_;
    Action hover_ = Action::None;
    std::wstring status_;
    std::optional<Model> model_;
    Painter painter_;
    Toolbar toolbar_;
    HWND editor_ = nullptr;
    HFONT editorFont_ = nullptr;
    std::size_t editIndex_ = 0;

    bool useSoftware_ = false;
    ComPtr<ID2D1Factory> factory_;
    ComPtr<ID2D1RenderTarget> target_;
    ComPtr<ID2D1DCRenderTarget> dcTarget_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1StrokeStyle> dashed_;
    std::vector<Tile> tiles_;
};

std::unique_ptr<Overlay> active;

Monitor Overlay::monitorAt(POINT point) const {
    point.x += desktop_.left;
    point.y += desktop_.top;
    const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return {clientArea(), 96};

    UINT dpiX = 96;
    UINT dpiY = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
        dpiX = GetDpiForWindow(window_);
    }
    OffsetRect(&info.rcMonitor, -desktop_.left, -desktop_.top);
    RECT visible{};
    const RECT client = clientArea();
    IntersectRect(&visible, &info.rcMonitor, &client);
    return {visible, dpiX ? dpiX : 96};
}

void Overlay::close() {
    const HWND previous = previous_;
    const bool restorePrevious = GetForegroundWindow() == window_ && IsWindow(previous);
    DestroyWindow(window_);
    if (restorePrevious) SetForegroundWindow(previous);
}

void Overlay::select(RECT area, POINT start, POINT end) {
    if (IsRectEmpty(&area)) return;
    selection_ = area;
    model_.emplace(imglable::Size{Width(area), Height(area)}, uiLanguage_, annotationLanguage_);
    selectionScale_ = monitorAt(start).dpi / 96.0f;
    end.x = std::clamp(end.x, area.left, area.right - 1);
    end.y = std::clamp(end.y, area.top, area.bottom - 1);
    toolbarMonitor_ = monitorAt(end);
    toolbar_.layout(toolbarMonitor_.area, selection_, toolbarMonitor_.dpi / 96.0f, false, uiLanguage_);
    painter_.setBackground(frame_, selection_);
    updateLayout();
}

void Overlay::updateLayout() {
    const bool adding = model_->tool() == Tool::Add;
    if (adding != adding_) {
        adding_ = adding;
        toolbar_.layout(toolbarMonitor_.area, selection_, toolbarMonitor_.dpi / 96.0f, adding_, uiLanguage_);
    }
    labelsFit_ = painter_.layout(*model_, selectionScale_);
    repaint();
}

std::optional<std::size_t> Overlay::labelAt(POINT point) const {
    if (!model_ || !PtInRect(&selection_, point)) return std::nullopt;
    point.x -= selection_.left;
    point.y -= selection_.top;
    const auto& labels = painter_.labels();
    for (std::size_t i = labels.size(); i > 0; --i) {
        if (PtInRect(&labels[i - 1], point)) return i - 1;
    }
    return std::nullopt;
}

RECT Overlay::labelPreview(const Drag& drag, POINT end) const {
    RECT result = drag.originalLabel;
    const int width = Width(result);
    const int height = Height(result);
    const LONG left = std::clamp(result.left + end.x - drag.first.x,
                                 0L, std::max(0L, selection_.right - selection_.left - width));
    const LONG top = std::clamp(result.top + end.y - drag.first.y,
                                0L, std::max(0L, selection_.bottom - selection_.top - height));
    OffsetRect(&result, left - result.left, top - result.top);
    return result;
}

void Overlay::leftDown(POINT point, bool doubleClick) {
    if (drag_.gesture != Gesture::None) return;
    commitEdit(true);

    drag_.first = drag_.last = point;
    if (!model_) {
        const RECT client = clientArea();
        if (!PtInRect(&client, point)) return;
        drag_.gesture = Gesture::Selection;
    } else {
        const Action action = toolbar_.hit(point);
        const auto label = action == Action::None ? labelAt(point) : std::nullopt;
        if (action == Action::Panel) {
            drag_.gesture = Gesture::Toolbar;
        } else if (action != Action::None) {
            drag_.gesture = Gesture::Button;
            drag_.action = action;
        } else if (label) {
            if (doubleClick) {
                openEditor(*label);
                return;
            }
            drag_.gesture = Gesture::Label;
            drag_.label = *label;
            drag_.originalLabel = painter_.labels()[*label];
        } else if (PtInRect(&selection_, point)) {
            drag_.gesture = Gesture::Box;
        } else {
            return;
        }
    }

    SetCapture(window_);
    updateCursor();
    repaint();
}

void Overlay::mouseMove(POINT point) {
    if (!trackingMouse_) {
        TRACKMOUSEEVENT event{sizeof(event), TME_LEAVE, window_, 0};
        trackingMouse_ = TrackMouseEvent(&event) != FALSE;
    }

    const bool moved = point.x != drag_.last.x || point.y != drag_.last.y;
    if (drag_.gesture == Gesture::Toolbar && moved) {
        toolbar_.shift(point.x - drag_.last.x, point.y - drag_.last.y);
    }
    drag_.last = point;
    const Action hover = model_ ? toolbar_.hit(point) : Action::None;
    if (hover != hover_ || (moved && drag_.gesture != Gesture::None)) repaint();
    hover_ = hover;
    updateCursor();
}

void Overlay::clearDrag() {
    if (drag_.gesture == Gesture::None) return;
    drag_ = {};
    if (GetCapture() == window_) ReleaseCapture();
    repaint();
}

void Overlay::leftUp(POINT point) {
    const Drag completed = drag_;
    clearDrag();
    switch (completed.gesture) {
        case Gesture::Selection:
            select(BoundsBetween(completed.first, point, clientArea()), completed.first, point);
            break;
        case Gesture::Box:
            addBox(BoundsBetween(completed.first, point, selection_));
            break;
        case Gesture::Label: {
            const int distance = std::max(std::abs(point.x - completed.first.x),
                                          std::abs(point.y - completed.first.y));
            if (distance >= std::max(2, static_cast<int>(std::lround(3 * selectionScale_)))) {
                const auto dest = labelPreview(completed, point);
                if ((dest.left != completed.originalLabel.left || dest.top != completed.originalLabel.top) &&
                    model_->moveLabel(completed.label, {dest.left, dest.top})) {
                    status_.clear();
                    updateLayout();
                }
            }
            break;
        }
        case Gesture::Toolbar:
            toolbar_.shift(point.x - completed.last.x, point.y - completed.last.y);
            break;
        case Gesture::Button:
            if (toolbar_.hit(point) == completed.action) perform(completed.action);
            break;
        case Gesture::None:
            break;
    }
}

void Overlay::updateCursor() const {
    POINT point{};
    if (!GetCursorPos(&point) || !ScreenToClient(window_, &point)) return;
    LPCWSTR cursor = IDC_ARROW;
    if (drag_.gesture == Gesture::Label || drag_.gesture == Gesture::Toolbar) {
        cursor = IDC_SIZEALL;
    } else if (!model_ || drag_.gesture == Gesture::Box) {
        cursor = IDC_CROSS;
    } else {
        const Action action = toolbar_.hit(point);
        if (action == Action::Panel) cursor = IDC_SIZEALL;
        else if (action != Action::None) cursor = IDC_HAND;
        else if (labelAt(point)) cursor = IDC_SIZEALL;
        else if (PtInRect(&selection_, point)) cursor = IDC_CROSS;
    }
    SetCursor(LoadCursorW(nullptr, cursor));
}

void Overlay::addBox(RECT area) {
    if (IsRectEmpty(&area)) return;
    OffsetRect(&area, -selection_.left, -selection_.top);
    const auto added = model_->addBox({area.left, area.top, area.right, area.bottom});
    status_ = added.accepted ? L"" : model_->hint();
    updateLayout();
    if (added.editIndex) openEditor(*added.editIndex);
}

void Overlay::perform(Action action) {
    if (action == Action::Finish) {
        finish();
        return;
    }

    bool accepted = true;
    switch (action) {
        case Action::Design: accepted = model_->selectTool(Tool::Design); break;
        case Action::Reference: accepted = model_->selectTool(Tool::Reference); break;
        case Action::Delete: accepted = model_->selectTool(Tool::Delete); break;
        case Action::Move: accepted = model_->selectTool(Tool::Move); break;
        case Action::Add: accepted = model_->selectTool(Tool::Add); break;
        case Action::BlankAdd: accepted = model_->selectAddMode(AddMode::Blank); break;
        case Action::ReferenceAdd: accepted = model_->selectAddMode(AddMode::Reference); break;
        case Action::Undo: model_->undo(); break;
        default: return;
    }
    status_ = accepted ? L"" : model_->hint();
    updateLayout();
}

void Overlay::finish() {
    if (!model_->canFinish()) {
        status_ = model_->hint();
    } else if (!labelsFit_) {
        status_ = strings::LabelLayoutProblem.in(uiLanguage_);
    } else {
        Frame cropped;
        if (!CropFrame(frame_, selection_, cropped) || !painter_.compose(cropped, *model_)) {
            status_ = strings::ComposeFailed.in(uiLanguage_);
        } else if (!CopyFrame(window_, cropped)) {
            status_ = strings::ClipboardFailed.in(uiLanguage_);
        } else {
            close();
            return;
        }
    }
    repaint();
}

RECT Overlay::editorArea(RECT anchor, Monitor monitor) const {
    const int gap = MulDiv(8, monitor.dpi, 96);
    const int width = std::min(Width(monitor.area), MulDiv(340, monitor.dpi, 96));
    const int height = std::min(Height(monitor.area), MulDiv(96, monitor.dpi, 96));
    const RECT panel = toolbar_.button(Action::Panel);
    RECT best{};
    int overlap = width * height + 1;
    for (const POINT position : {POINT{anchor.left, anchor.bottom + gap},
                                 POINT{anchor.left, anchor.top - gap - height},
                                 POINT{panel.right + gap, anchor.top},
                                 POINT{panel.left - gap - width, anchor.top},
                                 POINT{anchor.left, panel.bottom + gap},
                                 POINT{anchor.left, panel.top - gap - height}}) {
        const LONG x = std::clamp(position.x, monitor.area.left, monitor.area.right - width);
        const LONG y = std::clamp(position.y, monitor.area.top, monitor.area.bottom - height);
        const RECT candidate{x, y, x + width, y + height};
        RECT intersection{};
        IntersectRect(&intersection, &candidate, &panel);
        const int candidateOverlap = Width(intersection) * Height(intersection);
        if (candidateOverlap < overlap) {
            best = candidate;
            overlap = candidateOverlap;
        }
        if (overlap == 0) break;
    }
    return best;
}

void Overlay::openEditor(std::size_t index) {
    const auto& annotation = model_->annotations()[index];
    RECT anchor{annotation.box.left, annotation.box.top, annotation.box.right, annotation.box.bottom};
    const auto& labels = painter_.labels();
    if (index < labels.size() && !IsRectEmpty(&labels[index])) anchor = labels[index];
    OffsetRect(&anchor, selection_.left, selection_.top);
    const Monitor monitor = monitorAt({anchor.left + Width(anchor) / 2, anchor.top + Height(anchor) / 2});
    const auto area = editorArea(anchor, monitor);
    editor_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", model_->noteFor(index).c_str(),
                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                             area.left, area.top, Width(area), Height(area), window_, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!editor_) {
        status_ = strings::EditorFailed.in(uiLanguage_);
        repaint();
        return;
    }

    editIndex_ = index;
    editorFont_ = CreateFontW(-MulDiv(16, monitor.dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                             FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH, imglable::fontFamily(uiLanguage_));
    SendMessageW(editor_, WM_SETFONT, reinterpret_cast<WPARAM>(editorFont_), TRUE);
    const int length = GetWindowTextLengthW(editor_);
    SendMessageW(editor_, EM_SETSEL, length, length);
    SendMessageW(editor_, EM_SCROLLCARET, 0, 0);
    SetFocus(editor_);
    repaint();
}

void Overlay::commitEdit(bool focusOverlay) {
    if (!editor_) return;
    const HWND editor = std::exchange(editor_, nullptr);
    if (focusOverlay && GetFocus() == editor) {
        if (HIMC context = ImmGetContext(editor)) {
            ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_COMPLETE, 0);
            ImmReleaseContext(editor, context);
        }
        SetFocus(window_);
    }
    const int length = GetWindowTextLengthW(editor);
    std::wstring note(static_cast<std::size_t>(length) + 1, L'\0');
    note.resize(GetWindowTextW(editor, note.data(), length + 1));
    DestroyWindow(editor);
    if (editorFont_) DeleteObject(std::exchange(editorFont_, nullptr));
    if (model_->editNote(editIndex_, std::move(note))) {
        status_.clear();
        updateLayout();
    } else {
        repaint();
    }
}

bool Overlay::createTiles() {
    const int maxSide = static_cast<int>(target_->GetMaximumBitmapSize());
    if (maxSide <= 0) return false;
    const auto pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
    const UINT32 pitch = static_cast<UINT32>(frame_.width * sizeof(std::uint32_t));
    for (int y = 0; y < frame_.height; y += maxSide) {
        for (int x = 0; x < frame_.width; x += maxSide) {
            const int width = std::min(maxSide, frame_.width - x);
            const int height = std::min(maxSide, frame_.height - y);
            Tile tile{{x, y, x + width, y + height}, {}};
            const auto* pixels = frame_.pixels.data() + static_cast<std::size_t>(y) * frame_.width + x;
            const HRESULT result = target_->CreateBitmap(D2D1::SizeU(width, height), pixels, pitch,
                D2D1::BitmapProperties(pixelFormat, 96.0f, 96.0f), tile.bitmap.GetAddressOf());
            if (FAILED(result)) return false;
            tiles_.push_back(std::move(tile));
        }
    }
    return true;
}

bool Overlay::createTarget(HDC dc) {
    if (!factory_ && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                             factory_.GetAddressOf()))) return false;

    // A DC acquired with WS_CLIPCHILDREN leaves the native editor in the foreground.
    const bool needsDc = useSoftware_ || editor_;
    if (target_ && (dcTarget_ != nullptr) != needsDc) resetTarget();
    if (!target_) {
        const auto pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                             pixelFormat, 96.0f, 96.0f);
        if (needsDc) {
            if (FAILED(factory_->CreateDCRenderTarget(&properties, dcTarget_.GetAddressOf()))) return false;
            target_ = dcTarget_;
        } else {
            ComPtr<ID2D1HwndRenderTarget> windowTarget;
            const auto windowProperties = D2D1::HwndRenderTargetProperties(window_,
                D2D1::SizeU(frame_.width, frame_.height));
            if (FAILED(factory_->CreateHwndRenderTarget(properties, windowProperties,
                                                        windowTarget.GetAddressOf()))) return false;
            target_ = windowTarget;
        }

        if (FAILED(target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),
                                                  brush_.GetAddressOf())) || !createTiles()) {
            return false;
        }
        if (!dashed_) {
            const auto stroke = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_DASH);
            factory_->CreateStrokeStyle(stroke, nullptr, 0, dashed_.GetAddressOf());
        }
    }
    const RECT client = clientArea();
    return !dcTarget_ || SUCCEEDED(dcTarget_->BindDC(dc, &client));
}

void Overlay::resetTarget() {
    tiles_.clear();
    brush_.Reset();
    dcTarget_.Reset();
    target_.Reset();
}

bool Overlay::render(HDC dc) {
    if (!createTarget(dc)) return false;
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    for (const auto& tile : tiles_) {
        target_->DrawBitmap(tile.bitmap.Get(), FloatRect(tile.area), 1.0f,
                            D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }

    RECT visible = selection_;
    if (drag_.gesture == Gesture::Selection) visible = BoundsBetween(drag_.first, drag_.last, clientArea());
    brush_->SetColor(D2D1::ColorF(0.04f, 0.06f, 0.10f, 0.42f));
    const LONG right = frame_.width;
    const LONG bottom = frame_.height;
    for (const RECT shade : {RECT{0, 0, right, visible.top}, RECT{0, visible.bottom, right, bottom},
                            RECT{0, visible.top, visible.left, visible.bottom},
                            RECT{visible.right, visible.top, right, visible.bottom}}) {
        target_->FillRectangle(FloatRect(shade), brush_.Get());
    }

    if (!IsRectEmpty(&visible)) {
        brush_->SetColor(D2D1::ColorF(0.29f, 0.65f, 1.0f));
        target_->DrawRectangle(FloatRect(visible), brush_.Get(), 2.0f);
    }
    if (model_) {
        target_->PushAxisAlignedClip(FloatRect(selection_), D2D1_ANTIALIAS_MODE_ALIASED);
        target_->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(selection_.left),
                                                          static_cast<float>(selection_.top)));
        painter_.draw(target_.Get(), *model_);
        target_->SetTransform(D2D1::Matrix3x2F::Identity());

        RECT preview{};
        if (drag_.gesture == Gesture::Box) {
            preview = BoundsBetween(drag_.first, drag_.last, selection_);
        } else if (drag_.gesture == Gesture::Label) {
            preview = labelPreview(drag_, drag_.last);
            OffsetRect(&preview, selection_.left, selection_.top);
        }
        if (!IsRectEmpty(&preview)) {
            brush_->SetColor(D2D1::ColorF(0.04f, 0.09f, 0.14f));
            target_->DrawRectangle(FloatRect(preview), brush_.Get(), 3.0f);
            brush_->SetColor(D2D1::ColorF(0.60f, 0.82f, 1.0f));
            target_->DrawRectangle(FloatRect(preview), brush_.Get(), 1.5f, dashed_.Get());
        }
        target_->PopAxisAlignedClip();

        const std::wstring hint = !status_.empty() ? status_ :
            !labelsFit_ ? strings::LabelLayoutProblem.in(uiLanguage_) : model_->hint();
        toolbar_.draw(target_.Get(), *model_, hover_, hint, !status_.empty() || !labelsFit_);
    }
    return SUCCEEDED(target_->EndDraw());
}

void Overlay::paint() {
    PAINTSTRUCT paint{};
    const HDC dc = BeginPaint(window_, &paint);
    bool rendered = render(dc);
    if (!rendered && !useSoftware_ && !editor_) {
        resetTarget();
        useSoftware_ = true;
        rendered = render(dc);
    }
    if (!rendered) {
        resetTarget();
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = frame_.width;
        bitmap.bmiHeader.biHeight = -frame_.height;
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        StretchDIBits(dc, 0, 0, frame_.width, frame_.height, 0, 0, frame_.width, frame_.height,
                      frame_.pixels.data(), &bitmap, DIB_RGB_COLORS, SRCCOPY);
        RECT notice = monitorAt({frame_.width / 2, frame_.height / 2}).area;
        DrawTextW(dc, strings::OverlayDisplayFailed.in(uiLanguage_), -1, &notice,
                  DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }
    EndPaint(window_, &paint);
}

LRESULT Overlay::dispatch(UINT message, WPARAM wParam, LPARAM lParam) {
    const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    switch (message) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_LBUTTONDOWN: leftDown(point, false); return 0;
        case WM_LBUTTONDBLCLK: leftDown(point, true); return 0;
        case WM_LBUTTONUP: leftUp(point); return 0;
        case WM_MOUSEMOVE: mouseMove(point); return 0;
        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            hover_ = Action::None;
            repaint();
            return 0;
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            clearDrag();
            return 0;
        case WM_RBUTTONUP:
            if (model_ && drag_.gesture == Gesture::None) {
                commitEdit(true);
                model_->endGroup();
                status_ = model_->canFinish() ? L"" : model_->hint();
                repaint();
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && reinterpret_cast<HWND>(wParam) == window_) {
                updateCursor();
                return TRUE;
            }
            break;
        case WM_COMMAND:
            if (editor_ && reinterpret_cast<HWND>(lParam) == editor_ && HIWORD(wParam) == EN_KILLFOCUS) {
                PostMessageW(window_, CommitEditor, reinterpret_cast<WPARAM>(editor_), 0);
            }
            break;
        case CommitEditor:
            if (editor_ && reinterpret_cast<HWND>(wParam) == editor_ && GetFocus() != editor_) commitEdit(false);
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (IsEscape(window_, wParam)) {
                close();
                return 0;
            }
            break;
        case WM_DPICHANGED:
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_CLOSE:
            close();
            return 0;
        case WM_APP + 210:
        case WM_APP + 211: {
            if (!testProfile_) break;
            RECT rect{};
            if (model_ && message == WM_APP + 210 && wParam <= static_cast<WPARAM>(Action::Panel)) {
                rect = toolbar_.button(static_cast<Action>(wParam));
            } else if (model_ && message == WM_APP + 211 && wParam < painter_.labels().size()) {
                rect = painter_.labels()[wParam];
                if (!IsRectEmpty(&rect)) OffsetRect(&rect, selection_.left, selection_.top);
            }
            return IsRectEmpty(&rect) ? -1 : MAKELRESULT(rect.left + Width(rect) / 2,
                                                        rect.top + Height(rect) / 2);
        }
        case WM_APP + 212:
            if (testProfile_) return model_ ? static_cast<LRESULT>(model_->annotations().size()) : -1;
            break;
        default:
            break;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

LRESULT CALLBACK Overlay::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<Overlay*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_NCDESTROY) {
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        if (self->editorFont_) DeleteObject(self->editorFont_);
        if (active.get() == self) active.reset();
        return DefWindowProcW(window, message, wParam, lParam);
    }
    return self->dispatch(message, wParam, lParam);
}

bool RegisterOverlay(HINSTANCE instance) {
    WNDCLASSW windowClass{};
    windowClass.style = CS_DBLCLKS;
    windowClass.lpfnWndProc = Overlay::WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    windowClass.lpszClassName = ClassName;
    return RegisterClassW(&windowClass) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

}  // namespace

bool StartOverlay(HWND owner, Language uiLanguage, Language annotationLanguage) {
    if (active) return true;
    const HWND previous = GetForegroundWindow();
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!RegisterOverlay(instance)) return false;

    RECT desktop{};
    Frame frame;
    if (!CaptureDesktop(frame, desktop)) return false;
    active = std::make_unique<Overlay>(std::move(frame), desktop, previous, uiLanguage, annotationLanguage);

    const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, ClassName,
        strings::ScreenshotAnnotation.in(uiLanguage),
        WS_POPUP | WS_CLIPCHILDREN, desktop.left, desktop.top, Width(desktop), Height(desktop),
        owner, nullptr, instance, active.get());
    if (!window) {
        active.reset();
        return false;
    }
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(window);
    UpdateWindow(window);
    return true;
}

bool OverlayActive() { return active != nullptr; }

void CancelOverlay() {
    if (active) active->close();
}

bool HandleOverlayMessage(MSG& message) {
    if (!active || (message.message != WM_KEYDOWN && message.message != WM_SYSKEYDOWN) ||
        !IsEscape(message.hwnd, message.wParam)) return false;

    const HWND window = active->window();
    if (message.hwnd != window && !IsChild(window, message.hwnd)) return false;
    active->close();
    return true;
}
