#pragma once

#include "localization.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace imglable {

struct Point {
    int x = 0;
    int y = 0;
};

struct Size {
    int width = 0;
    int height = 0;
};

struct Rect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

enum class Tool { Design, Reference, Delete, Move, Add };
enum class AddMode { Blank, Reference };
enum class Role { Design, Reference, Modify, Delete, MoveSource, MoveTarget, AddTarget };

const wchar_t* toolLabel(Tool tool, Language language = Language::SimplifiedChinese);
const wchar_t* roleLabel(Role role, Language language = Language::SimplifiedChinese);
bool isDashed(Role role);

struct Annotation {
    int number = 0;
    Role role = Role::Design;
    Rect box;
    std::wstring note;
    std::optional<Point> labelPosition;
};

struct AddBoxResult {
    bool accepted = false;
    std::optional<std::size_t> editIndex;
};

class Model {
public:
    explicit Model(Size selection, Language uiLanguage = Language::SimplifiedChinese);
    Model(Size selection, Language uiLanguage, Language annotationLanguage);

    Size selection() const { return selection_; }
    Language uiLanguage() const { return uiLanguage_; }
    Language annotationLanguage() const { return annotationLanguage_; }
    Tool tool() const { return tool_; }
    AddMode addMode() const { return addMode_; }
    const std::vector<Annotation>& annotations() const { return annotations_; }

    // Switching tools closes a valid reference group. An incomplete action stays active.
    bool selectTool(Tool tool);
    bool selectAddMode(AddMode mode);
    bool endGroup();

    AddBoxResult addBox(Rect box);
    const std::wstring& noteFor(std::size_t index) const;
    bool editNote(std::size_t index, std::wstring note);
    bool moveLabel(std::size_t index, Point position);
    bool canUndo() const { return !history_.empty(); }
    bool undo();

    bool canFinish() const;
    const wchar_t* hint() const;

private:
    struct ActiveGroup {
        std::size_t first;
        Tool tool;
        bool hasTarget;
    };

    struct UndoStep {
        std::size_t index;
        std::optional<Annotation> previous;
        std::optional<ActiveGroup> active;
        std::size_t groupRevision;
    };

    bool missingNote() const;
    bool incompleteGroup() const;
    bool blocked() const { return missingNote() || incompleteGroup(); }
    bool sharesNote(std::size_t index) const;
    std::size_t noteIndex(std::size_t index) const;
    void remember(std::size_t index);

    Size selection_;
    Language uiLanguage_;
    Language annotationLanguage_;
    Tool tool_ = Tool::Design;
    AddMode addMode_ = AddMode::Blank;
    std::vector<Annotation> annotations_;
    std::optional<ActiveGroup> active_;
    std::size_t groupRevision_ = 0;
    std::vector<UndoStep> history_;
};

}  // namespace imglable
