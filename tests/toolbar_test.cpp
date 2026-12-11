#include "toolbar.h"

#include <cassert>

namespace {

POINT center(RECT rect) {
    return {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
}

bool enclosed(RECT inner, RECT outer) {
    return inner.left >= outer.left && inner.top >= outer.top &&
           inner.right <= outer.right && inner.bottom <= outer.bottom;
}

void hitsToolsInOrderAndLeavesGapsClear() {
    Toolbar toolbar;
    assert(toolbar.hit({0, 0}) == Action::None);
    const RECT monitor{0, 0, 1920, 1080};
    const RECT selection{210, 140, 910, 560};
    toolbar.layout(monitor, selection, 1.0f, false);

    const auto panel = toolbar.button(Action::Panel);
    assert(enclosed(panel, monitor));
    assert(panel.top > selection.bottom);
    assert(toolbar.hit({panel.left + 13, panel.top + 25}) == Action::Panel);
    assert(toolbar.hit({panel.left + 18, panel.bottom - 10}) == Action::Panel);
    assert(toolbar.hit({panel.left - 1, panel.top}) == Action::None);
    assert(toolbar.hit({panel.right, panel.top}) == Action::None);
    assert(toolbar.hit({panel.left, panel.bottom}) == Action::None);

    constexpr Action mainActions[]{Action::Design, Action::Reference, Action::Delete, Action::Move,
                                   Action::Add, Action::Undo, Action::Finish};
    LONG previousRight = panel.left;
    for (const auto action : mainActions) {
        const auto rect = toolbar.button(action);
        assert(enclosed(rect, panel));
        assert(rect.left > previousRight);
        assert(toolbar.hit(center(rect)) == action);
        assert(toolbar.hit({rect.right, center(rect).y}) == Action::Panel);
        previousRight = rect.right;
    }

    const auto blank = toolbar.button(Action::BlankAdd);
    const auto reference = toolbar.button(Action::ReferenceAdd);
    assert(IsRectEmpty(&blank));
    assert(IsRectEmpty(&reference));

    toolbar.layout(monitor, selection, 1.0f, true);
    const auto expanded = toolbar.button(Action::Panel);
    assert(expanded.bottom > panel.bottom);
    const auto blankMode = toolbar.button(Action::BlankAdd);
    const auto referenceMode = toolbar.button(Action::ReferenceAdd);
    assert(enclosed(blankMode, expanded) && enclosed(referenceMode, expanded));
    assert(blankMode.top > toolbar.button(Action::Add).bottom);
    assert(blankMode.right < referenceMode.left);
    assert(toolbar.hit(center(blankMode)) == Action::BlankAdd);
    assert(toolbar.hit(center(referenceMode)) == Action::ReferenceAdd);
    assert(toolbar.hit({expanded.left + 18, center(blankMode).y}) == Action::None);
    assert(toolbar.hit({expanded.left + 18, expanded.bottom - 10}) == Action::Panel);
}

void prefersClearSpaceAroundSelection() {
    Toolbar toolbar;
    const RECT monitor{160, 100, 1760, 1000};
    const RECT atBottom{220, 360, 1080, 990};
    toolbar.layout(monitor, atBottom, 1.0f, true);
    auto panel = toolbar.button(Action::Panel);
    assert(enclosed(panel, monitor));
    assert(panel.bottom < atBottom.top);

    const RECT atLeft{90, 60, 970, 1020};
    toolbar.layout(monitor, atLeft, 1.0f, true);
    panel = toolbar.button(Action::Panel);
    assert(enclosed(panel, monitor));
    assert(panel.left > atLeft.right);
}

void keepsDraggedPanelInBoundsAndPreservesItsPosition() {
    Toolbar toolbar;
    const RECT monitor{-1920, -180, 0, 900};
    toolbar.layout(monitor, monitor, 1.5f, false);
    const auto initial = toolbar.button(Action::Panel);
    assert(enclosed(initial, monitor));

    toolbar.shift(-100000, -100000);
    auto panel = toolbar.button(Action::Panel);
    assert(panel.left == monitor.left && panel.top == monitor.top);
    assert(toolbar.hit(center(toolbar.button(Action::Design))) == Action::Design);

    toolbar.layout(monitor, monitor, 1.5f, true);
    panel = toolbar.button(Action::Panel);
    assert(panel.left == monitor.left && panel.top == monitor.top);
    assert(toolbar.hit(center(toolbar.button(Action::BlankAdd))) == Action::BlankAdd);

    toolbar.shift(100000, 100000);
    panel = toolbar.button(Action::Panel);
    assert(panel.right == monitor.right && panel.bottom == monitor.bottom);
    assert(toolbar.hit(center(toolbar.button(Action::ReferenceAdd))) == Action::ReferenceAdd);

    const RECT smallerSelection{-1660, 10, -850, 530};
    toolbar.layout(monitor, smallerSelection, 1.5f, false);
    panel = toolbar.button(Action::Panel);
    assert(panel.bottom < monitor.bottom && panel.right < monitor.right);
}

void fitsHighDpiWithinNarrowDisplay() {
    Toolbar toolbar;
    const RECT monitor{1200, 25, 1601, 825};
    toolbar.layout(monitor, monitor, 2.5f, true);
    const auto panel = toolbar.button(Action::Panel);
    assert(enclosed(panel, monitor));
    assert(toolbar.hit(center(toolbar.button(Action::Finish))) == Action::Finish);
    assert(toolbar.hit(center(toolbar.button(Action::ReferenceAdd))) == Action::ReferenceAdd);

    toolbar.layout({}, {}, 1.0f, true);
    assert(toolbar.hit({1204, 37}) == Action::None);
    const auto empty = toolbar.button(Action::Panel);
    assert(IsRectEmpty(&empty));
}

void fitsEnglishActionsAndModes() {
    Toolbar toolbar;
    const auto english = imglable::Language::English;
    const RECT monitor{-1600, 0, 0, 1000};
    const RECT selection{-1540, 95, -600, 500};
    toolbar.layout(monitor, selection, 1.0f, true);
    const auto chineseDesign = toolbar.button(Action::Design);
    toolbar.layout(monitor, selection, 1.0f, true, english);
    const auto panel = toolbar.button(Action::Panel);
    const auto englishDesign = toolbar.button(Action::Design);
    assert(englishDesign.right - englishDesign.left > chineseDesign.right - chineseDesign.left);
    assert(enclosed(panel, monitor));
    assert(toolbar.button(Action::BlankAdd).right < toolbar.button(Action::ReferenceAdd).left);

    const RECT narrow{0, 0, 375, 260};
    toolbar.layout(narrow, narrow, 2.0f, true, english);
    const auto narrowPanel = toolbar.button(Action::Panel);
    assert(enclosed(narrowPanel, narrow));
    for (auto action : {Action::Design, Action::Reference, Action::Delete, Action::Move, Action::Add,
                        Action::Undo, Action::Finish, Action::BlankAdd, Action::ReferenceAdd}) {
        const auto rect = toolbar.button(action);
        assert(enclosed(rect, narrowPanel) && toolbar.hit(center(rect)) == action);
    }
}

}  // namespace

int main() {
    hitsToolsInOrderAndLeavesGapsClear();
    prefersClearSpaceAroundSelection();
    keepsDraggedPanelInBoundsAndPreservesItsPosition();
    fitsHighDpiWithinNarrowDisplay();
    fitsEnglishActionsAndModes();
}
