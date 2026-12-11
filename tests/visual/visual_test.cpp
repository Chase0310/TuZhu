#include "fixture.h"
#include "paint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

using namespace imglable;
using namespace visual;

constexpr std::wstring_view groupNote = L"统一这组按钮的高度与圆角。\n以「提交评审」为准。";
constexpr std::wstring_view searchNote = L"增加项目搜索框。\n提示文字为「搜索项目」。";
constexpr std::wstring_view saveAsNote = L"增加「另存为」，沿用保存按钮样式。";
constexpr std::wstring_view longNoteHint = L"说明文字未能完整显示，请缩短文字或撤销。";

int failures = 0;

void expect(bool condition, std::string_view description) {
    if (!condition) {
        std::cerr << "FAIL " << description << '\n';
        ++failures;
    }
}

void require(bool condition, std::string_view description) {
    if (!condition) throw std::runtime_error(std::string(description));
}

constexpr std::array<int, 15> numbers{1, 2, 3, 3, 3, 3, 3, 4, 4, 5, 6, 6, 7, 8, 8};
constexpr std::array<Role, 15> roles{
    Role::Design, Role::Design, Role::Reference, Role::Modify, Role::Modify, Role::Modify,
    Role::Modify, Role::Reference, Role::Modify, Role::Delete, Role::MoveSource,
    Role::MoveTarget, Role::AddTarget, Role::Reference, Role::AddTarget,
};
constexpr std::array<std::wstring_view, 15> labels{
    L"设计不符", L"设计不符", L"参照，保持不变", L"待修改", L"待修改", L"待修改",
    L"待修改", L"参照，保持不变", L"待修改", L"删除", L"原位置", L"移到这里",
    L"在此增加", L"参照，保持不变", L"在此增加",
};
constexpr std::array<bool, 15> dashed{
    false, false, true, false, false, false, false, true, false, false, false, true,
    true, true, true,
};

Model createAnnotation(const Frame& source, float scale) {
    Model model({source.width, source.height});
    const auto add = [&](std::size_t i) { return model.addBox(scaled(objectBoxes[i], scale)); };
    require(add(0).accepted && add(1).accepted && model.canFinish(), "two unedited designs");
    require(model.selectTool(Tool::Reference), "select Reference");
    require(add(2).accepted && !model.canFinish(), "reference alone requires a target");
    for (std::size_t i = 3; i <= 6; ++i) require(add(i).accepted, "first reference group's target");
    require(model.editNote(2, std::wstring(groupNote)) && model.endGroup(), "finish first reference group");
    require(add(7).accepted && add(8).accepted, "second reference group");
    require(model.undo() && model.annotations().size() == 8 && !model.canFinish(), "undo second group's target");
    for (std::size_t i = 2; i <= 6; ++i) {
        require(model.annotations()[i].number == 3 && model.noteFor(i) == groupNote,
                "earlier reference group survives undo");
    }
    require(add(8).accepted, "replace second group's target");
    require(model.selectTool(Tool::Delete) && add(9).accepted, "switch automatically closes valid group");
    require(model.selectTool(Tool::Move) && add(10).accepted && !model.canFinish(), "move requires a destination");
    require(add(11).accepted && model.canFinish(), "finish move");
    require(model.selectAddMode(AddMode::Blank), "select blank Add mode");
    const auto addResult = add(12);
    require(addResult.accepted && addResult.editIndex == 12 && !model.canFinish(), "blank Add asks for a note");
    require(!model.editNote(12, L" \n　") && !model.canFinish(), "blank Add rejects whitespace-only note");
    require(model.editNote(12, std::wstring(searchNote)) && model.canFinish(), "blank Add with note");
    require(model.selectAddMode(AddMode::Reference), "select reference Add mode");
    require(add(13).accepted && !model.canFinish(), "reference Add requires a destination");
    const auto referenceResult = add(14);
    require(referenceResult.accepted && !referenceResult.editIndex && model.canFinish(),
            "reference Add can finish without a note");
    require(model.editNote(14, std::wstring(saveAsNote)) && model.canFinish(), "name the new button");
    require(model.annotations().size() == numbers.size(), "all boxes present");
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const auto& annotation = model.annotations()[i];
        require(annotation.number == numbers[i] && annotation.role == roles[i] &&
                roleLabel(annotation.role) == labels[i] && isDashed(annotation.role) == dashed[i],
                "action labels, group numbers and stroke semantics");
    }
    require(model.annotations()[0].note.empty() && model.annotations()[1].note.empty(),
            "independent design annotations have no note");
    return model;
}

RECT winRect(Rect r) { return {r.left, r.top, r.right, r.bottom}; }

bool contains(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

bool equal(const RECT& a, const RECT& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

bool intersects(const RECT& a, const RECT& b) {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

bool inside(const RECT& r, const Frame& frame) {
    return r.left >= 0 && r.top >= 0 && r.right <= frame.width && r.bottom <= frame.height &&
           r.right > r.left && r.bottom > r.top;
}

std::uint32_t pixel(const Frame& frame, int x, int y) {
    return frame.pixels[static_cast<std::size_t>(y) * frame.width + x];
}

bool isInk(std::uint32_t source, std::uint32_t background) {
    for (const unsigned shift : {0, 8, 16}) {
        const int a = (source >> shift) & 0xff;
        const int b = (background >> shift) & 0xff;
        if (std::abs(a - b) >= 32) return true;
    }
    return false;
}

void checkCardInk(const Frame& gray, const RECT& card, float scale) {
    int bright = 0;
    int dark = 0;
    const int inset = at(5, scale);
    for (int y = card.top + inset; y < card.bottom - inset; ++y) {
        for (int x = card.left + inset; x < card.right - inset; ++x) {
            const auto value = pixel(gray, x, y) & 0xff;
            bright += value >= 213;
            dark += value < 60;
        }
    }
    expect(bright >= 20 * scale * scale && dark >= 50 * scale * scale, "card contains contrasted text in grayscale");
}

void checkNoteInk(const Frame& gray, const RECT& card, float scale) {
    const int inset = at(6, scale);
    int bands = 0;
    bool previous = false;
    for (int y = card.top + at(29, scale); y < card.bottom - inset; ++y) {
        int bright = 0;
        for (int x = card.left + inset; x < card.right - inset; ++x) {
            bright += (pixel(gray, x, y) & 0xff) >= 175;
        }
        const bool row = bright >= at(4, scale);
        bands += row && !previous;
        previous = row;
    }
    expect(bands >= 2, "two visible lines of note ink inside the card");
}

struct Edges {
    int darkColumns = 0;
    int transitions = 0;
    int width = 0;
};

Edges strokeSample(const Frame& gray, Rect box, float scale) {
    Edges sample;
    bool previous = false;
    const int setback = at(31, scale);
    for (int x = box.left + setback; x < box.right - setback; ++x) {
        bool dark = false;
        for (int dy = 0; dy <= at(4, scale); ++dy) {
            dark |= (pixel(gray, x, box.bottom - 1 - dy) & 0xff) < 173;
        }
        sample.transitions += sample.width > 0 && dark != previous;
        sample.darkColumns += dark;
        ++sample.width;
        previous = dark;
    }
    return sample;
}

void checkAllowlist(const Frame& source, const Frame& result, const Model& model,
                    const std::vector<RECT>& cards, const std::vector<RECT>& markers, float scale) {
    // Mark only the bounded frame strokes, labels and optional detached numeric markers.
    std::vector<unsigned char> allowed(result.pixels.size(), 0);
    const auto mark = [&](RECT r) {
        for (LONG y = std::max(0L, r.top); y < std::min<LONG>(result.height, r.bottom); ++y) {
            for (LONG x = std::max(0L, r.left); x < std::min<LONG>(result.width, r.right); ++x) {
                allowed[static_cast<std::size_t>(y) * result.width + x] = 1;
            }
        }
    };
    const LONG width = at(5, scale);
    int detached = 0;
    require(cards.size() == markers.size(), "one optional numeric marker for each annotation");
    for (std::size_t i = 0; i < cards.size(); ++i) {
        const auto box = winRect(model.annotations()[i].box);
        const auto card = cards[i];
        mark(card);
        mark({box.left - 1, box.top - 1, box.right + 1, box.top + width});
        mark({box.left - 1, box.bottom - width, box.right + 1, box.bottom + 1});
        mark({box.left - 1, box.top, box.left + width, box.bottom});
        mark({box.right - width, box.top, box.right + 1, box.bottom});
        const auto marker = markers[i];
        if (marker.right > marker.left && marker.bottom > marker.top) {
            expect(inside(marker, result), "detached number marker stays inside the selection");
            expect(!intersects(box, marker), "detached number does not obscure its object");
            mark({marker.left - 1, marker.top - 1, marker.right + 1, marker.bottom + 1});
            ++detached;
        }
    }
    std::size_t changed = 0;
    std::size_t unexpected = 0;
    std::size_t changedKey = 0;
    std::size_t changedKeyInk = 0;
    for (std::size_t i = 0; i < result.pixels.size(); ++i) {
        if (source.pixels[i] == result.pixels[i]) continue;
        ++changed;
        unexpected += !allowed[i];
    }
    for (std::size_t i = 0; i < keyAreas.size(); ++i) {
        const auto area = keyAreas[i];
        const auto box = scaled(area.bounds, scale);
        std::size_t areaChanges = 0;
        std::size_t inkChanges = 0;
        std::size_t originalInk = 0;
        for (int y = box.top; y < box.bottom; ++y) {
            for (int x = box.left; x < box.right; ++x) {
                const auto original = pixel(source, x, y);
                const bool ink = isInk(original, area.background);
                const bool differs = original != pixel(result, x, y);
                originalInk += ink;
                areaChanges += differs;
                inkChanges += differs && ink;
            }
        }
        expect(originalInk > 50, "protected key area contains recognizable foreground pixels");
        changedKey += areaChanges;
        changedKeyInk += inkChanges;
        if (areaChanges) std::cout << " key[" << i << "]=" << areaChanges << '/' << inkChanges;
    }
    std::cout << " changed=" << changed << " outside=" << unexpected << " key=" << changedKey
              << " ink=" << changedKeyInk << " detached=" << detached;
    expect(changed > 0 && unexpected == 0, "composition changes only frame strokes and annotation cards");
    expect(changedKeyInk == 0, "original text and key UI foreground pixels are preserved");
    expect(std::all_of(result.pixels.begin(), result.pixels.end(), [](std::uint32_t p) {
        return (p >> 24) == 255;
    }), "composition retains opaque pixels");
}

void mixedScene(float scale, const std::filesystem::path& output) {
    const auto source = makeScene(scale);
    auto model = createAnnotation(source, scale);
    auto result = source;
    Painter painter;
    painter.setBackground(source, {0, 0, source.width, source.height});
    require(painter.layout(model, scale), "all annotation cards fit");
    const auto labelRects = painter.labels();
    require(painter.compose(result, model), "production image composition");
    const auto gray = grayscale(result);
    std::cout << "DPI " << at(96, scale) << " " << source.width << 'x' << source.height;
    checkAllowlist(source, result, model, labelRects, painter.markers(), scale);
    int minSolid = 100;
    int minDash = 100;
    int maxDash = 0;
    int collisions = 0;
    int insideBoxes = 0;
    for (std::size_t i = 0; i < labelRects.size(); ++i) {
        const auto card = labelRects[i];
        require(inside(card, result), "card is fully in the composed image");
        expect(equal(card, painter.labels()[i]), "composition preserves preview card position");
        insideBoxes += intersects(card, winRect(model.annotations()[i].box));
        for (std::size_t j = 0; j < i; ++j) collisions += intersects(card, labelRects[j]);
        checkCardInk(gray, card, scale);
        const auto sampled = strokeSample(gray, model.annotations()[i].box, scale);
        const int darkPercent = sampled.darkColumns * 100 / sampled.width;
        if (dashed[i]) {
            minDash = (std::min)(minDash, darkPercent);
            maxDash = (std::max)(maxDash, darkPercent);
            expect(darkPercent >= 23 && darkPercent <= 85 && sampled.transitions >= 10,
                   "grayscale dashed outline retains alternating gaps");
        } else {
            minSolid = (std::min)(minSolid, darkPercent);
            expect(darkPercent >= 95 && sampled.transitions <= 2,
                   "grayscale solid outline is continuous");
        }
    }
    checkNoteInk(gray, labelRects[2], scale);
    checkNoteInk(gray, labelRects[12], scale);
    expect(collisions == 0, "automatic cards avoid one another");
    expect(insideBoxes == 0, "automatic cards sit outside their own objects when space is available");
    const auto edge = labelRects[0];
    expect(std::max(source.width - edge.right, 0L) < at(200, scale) && edge.top < at(80, scale),
           "edge object keeps card nearby and inside the selection");
    std::cout << " cards=" << labelRects.size() << " collisions=" << collisions << " own=" << insideBoxes
              << " min-solid=" << minSolid << "% dashed=" << minDash << '-' << maxDash << "%"
              << " card[1]=" << edge.left << ',' << edge.top << ',' << edge.right << ',' << edge.bottom << '\n';
    if (scale == 1.0f) {
        save(result, output / L"visual-color.png");
        save(gray, output / L"visual-gray.png");
        save(makePreview(result, model, scale), output / L"visual-toolbar.png");
    }

    const Point pinned{at(785, scale), at(519, scale)};
    require(model.moveLabel(7, pinned), "drag the reference label to clear space");
    require(painter.layout(model, scale), "dragged layout remains usable");
    auto moved = source;
    require(painter.compose(moved, model), "compose after label drag");
    const auto dragged = painter.labels()[7];
    expect(inside(dragged, moved) && dragged.left == pinned.x && dragged.top == pinned.y &&
           !equal(dragged, labelRects[7]), "dragged card follows requested position and stays in bounds");
    expect(model.annotations()[7].number == 4 && model.annotations()[7].role == Role::Reference,
           "dragging the card preserves the original reference relationship");
    const auto marker = painter.markers()[7];
    expect(inside(marker, moved) && !intersects(marker, winRect(model.annotations()[7].box)),
           "detached card keeps a numeric marker outside its original box");
    std::cout << "Dragged DPI " << at(96, scale) << " card[4]=" << dragged.left << ',' << dragged.top
              << ',' << dragged.right << ',' << dragged.bottom;
    checkAllowlist(source, moved, model, painter.labels(), painter.markers(), scale);
    std::cout << '\n';
}

void longNote(float scale, const std::filesystem::path& output) {
    const auto source = paintFrame(at(299, scale), at(103, scale), [](ID2D1RenderTarget* target) {
        target->Clear(D2D1::ColorF(0xf6f7fb));
    });
    auto result = source;
    Model model({source.width, source.height});
    require(model.selectAddMode(AddMode::Blank) && model.addBox(scaled({7, 57, 107, 98}, scale)).accepted,
            "setup long note");
    std::wstring stress;
    for (int i = 0; i < 80; ++i) stress += L"这是用于验证说明显示与边界的长文本。";
    require(model.editNote(0, stress) && model.canFinish(), "model accepts the long note for editing");
    Painter painter;
    painter.setBackground(source, {0, 0, source.width, source.height});
    const bool fits = painter.layout(model, scale);
    expect(!fits, "excessive note cannot be laid out completely");
    expect(!painter.compose(result, model) && result.pixels == source.pixels,
           "composition rejects excessive note without changing source pixels");
    require(painter.labels().size() == 1, "overlong note retains a single edit target");
    const auto editTarget = painter.labels()[0];
    expect(inside(editTarget, source), "edit target remains visible after long-note failure");
    if (scale == 1.0f) {
        const auto preview = paintFrame(620, 275, [&](ID2D1RenderTarget* target) {
            target->Clear(D2D1::ColorF(0x33394b));
            const auto offset = D2D1::Matrix3x2F::Translation(160, 16);
            target->SetTransform(offset);
            target->PushAxisAlignedClip(D2D1::RectF(0, 0, 299, 103), D2D1_ANTIALIAS_MODE_ALIASED);
            target->Clear(D2D1::ColorF(0xf6f7fb));
            painter.draw(target, model);
            target->PopAxisAlignedClip();
            target->SetTransform(D2D1::Matrix3x2F::Identity());
            Toolbar toolbar;
            toolbar.layout({0, 0, 620, 275}, {160, 16, 459, 119}, scale, true);
            toolbar.draw(target, model, Action::None, std::wstring(longNoteHint), true);
        });
        save(preview, output / L"visual-long-note.png");
    }
    require(model.editNote(0, L"增加名称筛选框。\n提示文字为「查找」。"), "shorten note for retry");
    require(model.moveLabel(0, {source.width + 100, source.height + 100}), "drag label past both edges");
    expect(painter.layout(model, scale) && painter.compose(result, model), "shorter note can be composed");
    const auto clamped = painter.labels()[0];
    expect(inside(clamped, result) && clamped.right == result.width && clamped.bottom == result.height,
           "manual label drag clamps the entire card at the right and bottom");
    if (inside(clamped, result)) checkNoteInk(grayscale(result), clamped, scale);
    std::cout << "Long note DPI " << at(96, scale) << " length=" << stress.size()
              << " fits=" << fits << " edit=" << editTarget.left << ',' << editTarget.top << ','
              << editTarget.right << ',' << editTarget.bottom << " retry=" << clamped.left << ','
              << clamped.top << ',' << clamped.right << ',' << clamped.bottom << '\n';
}

void englishToolbar(float scale, const std::filesystem::path& output) {
    const int width = scale == 2.0f ? 600 : 1100;
    const int height = 360;
    const RECT selection{75, 25, width - 75, 110};
    const SIZE size{selection.right - selection.left, selection.bottom - selection.top};
    Model model({static_cast<int>(size.cx), static_cast<int>(size.cy)}, Language::English);
    require(model.selectAddMode(AddMode::Reference), "English toolbar reference-add mode");
    Toolbar toolbar;
    toolbar.layout({0, 0, width, height}, selection, scale, true, Language::English);

    const auto image = paintFrame(width, height, [&](ID2D1RenderTarget* target) {
        target->Clear(D2D1::ColorF(0x33394b));
        toolbar.draw(target, model, Action::None, strings::LabelLayoutProblem.english, true);
    });
    constexpr std::array actions{Action::Design, Action::Reference, Action::Delete, Action::Move, Action::Add,
                                 Action::Undo, Action::Finish, Action::BlankAdd, Action::ReferenceAdd};
    for (const auto action : actions) {
        const auto button = toolbar.button(action);
        expect(inside(button, image), "English action stays in monitor bounds");
        const POINT center{(button.left + button.right) / 2, (button.top + button.bottom) / 2};
        expect(toolbar.hit(center) == action, "English action center hits the displayed button");
        for (const auto other : actions) {
            if (other != action) expect(!intersects(button, toolbar.button(other)), "English button targets do not overlap");
        }
    }
    const auto panel = toolbar.button(Action::Panel);
    expect(inside(panel, image), "English toolbar including the status message stays in monitor bounds");
    std::cout << "English toolbar DPI " << at(96, scale) << " monitor=" << width << 'x' << height
              << " panel=" << panel.left << ',' << panel.top << ',' << panel.right << ',' << panel.bottom << '\n';
    if (scale == 1.0f || scale == 2.0f) {
        save(image, output / (L"visual-toolbar-en-" + std::to_wstring(at(96, scale)) + L"dpi.png"));
    }
}

void runCases(const std::filesystem::path& output) {
    for (const auto test : {mixedScene, longNote, englishToolbar}) {
        for (const auto scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
            try {
                test(scale, output);
            } catch (const std::exception& e) {
                std::cerr << "FAIL DPI " << at(96, scale) << ' ' << e.what() << '\n';
                ++failures;
            }
        }
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        std::cerr << "Usage: visual_test <evidence-directory>\n";
        return EXIT_FAILURE;
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) return EXIT_FAILURE;
    try {
        const std::filesystem::path output(argv[1]);
        std::filesystem::create_directories(output);
        runCases(output);
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << e.what() << '\n';
        ++failures;
    }
    CoUninitialize();
    std::cout << "Failures " << failures << '\n';
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
