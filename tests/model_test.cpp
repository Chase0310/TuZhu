#include "model.h"

#include <cassert>
#include <random>
#include <string_view>

using namespace imglable;

namespace {

constexpr Rect box{5, 5, 20, 20};

void checkRect(const Rect& actual, const Rect& expected) {
    assert(actual.left == expected.left && actual.top == expected.top);
    assert(actual.right == expected.right && actual.bottom == expected.bottom);
}

void resolvesUiAndAnnotationLanguagesIndependently() {
#ifdef _WIN32
    const auto chinese = windowsLanguage(MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED));
    const auto english = windowsLanguage(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
    const auto french = windowsLanguage(MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH));
    assert(chinese == Language::SimplifiedChinese);
    assert(english == Language::English && french == Language::English);
#else
    constexpr auto chinese = Language::SimplifiedChinese;
    constexpr auto english = Language::English;
#endif
    assert(resolveLanguage(languagePreference(0), chinese) == chinese);
    assert(resolveLanguage(languagePreference(1), english) == chinese);
    assert(resolveLanguage(languagePreference(2), chinese) == english);
    assert(resolveLanguage(languagePreference(1000), english) == english);

    Model model({100, 80}, english, chinese);
    assert(model.uiLanguage() == english && model.annotationLanguage() == chinese);
    assert(std::wstring_view(toolLabel(model.tool(), model.uiLanguage())) == L"Design mismatch");
    assert(model.selectTool(Tool::Reference));
    assert(std::wstring_view(model.hint()) == L"First, draw a box around the reference item.");
    assert(model.addBox(box).accepted);
    assert(std::wstring_view(model.hint()) == L"Draw a box around at least one item to modify, or choose Undo.");
    assert(std::wstring_view(roleLabel(model.annotations()[0].role, model.annotationLanguage())) ==
           L"参照，保持不变");

    Model reversed({100, 80}, chinese, english);
    assert(reversed.selectTool(Tool::Add));
    assert(reversed.addBox(box).accepted);
    assert(std::wstring_view(reversed.hint()).find(L"撤销") != std::wstring_view::npos);
    assert(std::wstring_view(roleLabel(reversed.annotations()[0].role, reversed.annotationLanguage())) == L"Add here");
    assert(Model({100, 80}, english).annotationLanguage() == english);
}

void acceptsDesignWithoutNotes() {
    Model model({100, 80});
    assert(model.tool() == Tool::Design);
    assert(model.addBox({20, 20, 5, 5}).accepted);
    assert(model.addBox({-9, 70, 110, 90}).accepted);
    assert(!model.addBox({100, 20, 130, 40}).accepted);
    const auto& annotations = model.annotations();
    assert(annotations.size() == 2);
    checkRect(annotations[0].box, box);
    checkRect(annotations[1].box, {0, 70, 100, 80});
    assert(annotations[0].number == 1 && annotations[1].number == 2);
    assert(annotations[0].role == Role::Design && annotations[0].note.empty());
    assert(!isDashed(annotations[0].role));
    assert(model.canFinish());
    assert(!Model({0, 0}).canFinish());
}

void groupsReferencesAndSharesNotes() {
    Model model({100, 80});
    assert(model.selectTool(Tool::Reference));
    assert(model.addBox(box).accepted);
    assert(!model.canFinish());
    assert(!model.selectTool(Tool::Design));
    assert(!model.endGroup());
    assert(std::wstring_view(model.hint()).find(L"待修改") != std::wstring_view::npos);

    for (int target = 0; target < 4; ++target) assert(model.addBox(box).accepted);
    assert(model.canFinish());
    assert(model.endGroup());
    assert(model.addBox(box).accepted);
    assert(model.addBox(box).accepted);
    assert(model.canFinish());

    const auto& annotations = model.annotations();
    assert(annotations[0].role == Role::Reference);
    assert(std::wstring_view(roleLabel(annotations[0].role)) == L"参照，保持不变");
    assert(isDashed(annotations[0].role));
    for (std::size_t index = 1; index <= 4; ++index) {
        assert(annotations[index].role == Role::Modify);
        assert(!isDashed(annotations[index].role));
        assert(annotations[index].number == annotations[0].number);
    }
    assert(annotations[5].role == Role::Reference && annotations[6].role == Role::Modify);
    assert(annotations[5].number == annotations[6].number);
    assert(annotations[5].number != annotations[0].number);
    assert(model.undo());
    assert(annotations.size() == 6 && !model.canFinish());
    assert(model.undo());
    assert(annotations.size() == 5 && model.canFinish());

    assert(model.editNote(1, L"统一高度和圆角"));
    assert(model.noteFor(0) == L"统一高度和圆角");
    assert(model.noteFor(4) == L"统一高度和圆角");
    assert(model.editNote(4, L"统一高度"));
    assert(annotations[1].note == L"统一高度" && annotations[4].note.empty());
    assert(model.undo());
    assert(model.noteFor(0) == L"统一高度和圆角");
}

void keepsMixedToolsDistinctAndReopensAnIncompleteAction() {
    Model model({100, 80});
    assert(model.addBox(box).accepted);
    assert(model.selectTool(Tool::Reference));
    assert(model.addBox(box).accepted);
    assert(model.addBox(box).accepted);
    assert(model.selectTool(Tool::Delete));
    assert(model.addBox(box).accepted);
    assert(model.selectTool(Tool::Move));
    assert(model.addBox(box).accepted);
    assert(!model.canFinish());
    assert(!model.selectAddMode(AddMode::Reference));
    assert(std::wstring_view(model.hint()).find(L"移动目标") != std::wstring_view::npos);
    assert(model.addBox(box).accepted);
    assert(model.canFinish());
    assert(model.selectTool(Tool::Design));

    const auto& annotations = model.annotations();
    assert(annotations[0].number == 1);
    assert(annotations[1].number == 2 && annotations[2].number == 2);
    assert(annotations[3].number == 3 && annotations[3].role == Role::Delete);
    assert(annotations[4].number == 4 && annotations[5].number == 4);
    assert(annotations[4].role == Role::MoveSource && !isDashed(annotations[4].role));
    assert(annotations[5].role == Role::MoveTarget && isDashed(annotations[5].role));

    assert(model.undo());
    assert(model.tool() == Tool::Move && !model.canFinish());
    assert(model.undo());
    assert(model.canFinish());
    assert(model.undo());
    assert(model.undo());
    assert(model.tool() == Tool::Reference && !model.canFinish());
    assert(model.addBox(box).accepted);
    assert(model.canFinish());

    assert(model.selectTool(Tool::Add));
    assert(model.addBox(box).editIndex == 3);
    assert(model.editNote(3, L"增加图标"));
    assert(model.canFinish() && annotations[3].number == 3);
}

void addsWithAndWithoutExistingReference() {
    Model model({100, 80});
    assert(model.selectTool(Tool::Add));
    assert(model.addMode() == AddMode::Blank);
    const auto pending = model.addBox(box);
    assert(pending.accepted && pending.editIndex == 0 && !model.canFinish());
    assert(!model.editNote(*pending.editIndex, L" \u3000\t"));
    assert(!model.canFinish() && !model.addBox(box).accepted);
    assert(std::wstring_view(model.hint()).find(L"撤销") != std::wstring_view::npos);
    assert(model.editNote(*pending.editIndex, L"增加搜索框，提示文字为搜索项目"));
    assert(model.canFinish());
    assert(model.undo());
    assert(!model.canFinish());
    assert(model.undo());
    assert(model.annotations().empty() && model.canFinish());
    assert(model.addBox(box).editIndex == 0);
    assert(model.editNote(0, L"增加搜索框"));
    assert(model.selectAddMode(AddMode::Reference));
    const auto reference = model.addBox(box);
    assert(reference.accepted && !reference.editIndex && !model.canFinish());
    assert(!model.endGroup());
    const auto target = model.addBox(box);
    assert(target.accepted && !target.editIndex && model.canFinish());
    assert(model.editNote(2, L"另存为"));

    const auto& annotations = model.annotations();
    assert(annotations[0].role == Role::AddTarget && isDashed(annotations[0].role));
    assert(annotations[1].role == Role::Reference && annotations[2].role == Role::AddTarget);
    assert(annotations[0].number != annotations[1].number);
    assert(annotations[1].number == annotations[2].number);
    assert(annotations[1].note.empty() && annotations[2].note == L"另存为");
    assert(model.noteFor(1).empty());

    assert(model.selectTool(Tool::Design));
    assert(model.undo());
    assert(model.undo());
    assert(model.tool() == Tool::Add && model.addMode() == AddMode::Reference);
    assert(!model.canFinish());
    assert(model.addBox(box).accepted && model.canFinish());
}

void movesLabelsAndStartsWithNoPreviousAnnotations() {
    Model model({100, 80});
    assert(model.addBox(box).accepted);
    assert(model.editNote(0, L"字号改为 24 px"));
    assert(model.moveLabel(0, {150, -30}));
    const auto& annotation = model.annotations()[0];
    assert(annotation.labelPosition && annotation.labelPosition->x == 99);
    assert(annotation.labelPosition->y == 0);
    checkRect(annotation.box, box);
    assert(!model.moveLabel(0, {99, 0}));
    assert(model.undo());
    assert(!annotation.labelPosition && annotation.note == L"字号改为 24 px");
    assert(model.undo());
    assert(annotation.note.empty());
    assert(model.canUndo());

    Model next({100, 80});
    assert(next.annotations().empty() && !next.canUndo());
    assert(next.addBox(box).accepted && next.annotations()[0].number == 1);
}

bool hasCompleteGroups(const std::vector<Annotation>& annotations) {
    std::size_t first = 0;
    int number = 1;
    bool complete = true;
    while (first < annotations.size()) {
        assert(annotations[first].number == number++);
        auto end = first + 1;
        while (end < annotations.size() && annotations[end].number == annotations[first].number) ++end;

        const auto size = end - first;
        switch (annotations[first].role) {
            case Role::Design:
            case Role::Delete:
                assert(size == 1);
                break;
            case Role::AddTarget:
                assert(size == 1);
                complete = complete && !annotations[first].note.empty();
                break;
            case Role::MoveSource:
                assert(size <= 2);
                if (size == 2) assert(annotations[first + 1].role == Role::MoveTarget);
                complete = complete && size == 2;
                break;
            case Role::Reference:
                if (size > 1) {
                    if (annotations[first + 1].role == Role::AddTarget) {
                        assert(size == 2);
                    } else {
                        for (auto member = first + 1; member < end; ++member) {
                            assert(annotations[member].role == Role::Modify);
                        }
                    }
                }
                complete = complete && size > 1;
                break;
            default:
                assert(false && "a target must share the source's number");
                break;
        }
        first = end;
    }
    return complete;
}

void preservesGroupIntegrityThroughLongMixedSequences() {
    std::mt19937 random(0x91a75e);
    for (int session = 0; session < 12; ++session) {
        Model model({100, 80});
        for (int action = 0; action < 1000; ++action) {
            const auto count = model.annotations().size();
            switch (random() % 10) {
                case 0:
                case 1:
                case 2:
                    model.addBox(box);
                    break;
                case 3:
                    model.selectTool(static_cast<Tool>(random() % 5));
                    break;
                case 4:
                    model.selectAddMode(random() % 2 ? AddMode::Blank : AddMode::Reference);
                    break;
                case 5:
                    model.endGroup();
                    break;
                case 6:
                case 7:
                    model.undo();
                    break;
                case 8:
                    if (count) model.editNote(random() % count, random() % 2 ? L"说明" : L" ");
                    break;
                case 9:
                    if (count) model.editNote(count - 1, L"补充说明");
                    break;
            }
            assert(model.canFinish() == hasCompleteGroups(model.annotations()));
        }
    }
}

}  // namespace

int main() {
    resolvesUiAndAnnotationLanguagesIndependently();
    acceptsDesignWithoutNotes();
    groupsReferencesAndSharesNotes();
    keepsMixedToolsDistinctAndReopensAnIncompleteAction();
    addsWithAndWithoutExistingReference();
    movesLabelsAndStartsWithNoPreviousAnnotations();
    preservesGroupIntegrityThroughLongMixedSequences();
}
