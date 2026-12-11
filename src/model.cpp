#include "model.h"

#include <algorithm>
#include <utility>

namespace imglable {

const wchar_t* toolLabel(Tool tool, Language language) {
    switch (tool) {
        case Tool::Design: return strings::DesignMismatch.in(language);
        case Tool::Reference: return strings::ReferenceTool.in(language);
        case Tool::Delete: return strings::Delete.in(language);
        case Tool::Move: return strings::Move.in(language);
        case Tool::Add: return strings::Add.in(language);
    }
    return L"";
}

const wchar_t* roleLabel(Role role, Language language) {
    switch (role) {
        case Role::Design: return strings::DesignMismatch.in(language);
        case Role::Reference: return strings::ReferenceKeep.in(language);
        case Role::Modify: return strings::Modify.in(language);
        case Role::Delete: return strings::Delete.in(language);
        case Role::MoveSource: return strings::MoveSource.in(language);
        case Role::MoveTarget: return strings::MoveTarget.in(language);
        case Role::AddTarget: return strings::AddTarget.in(language);
    }
    return L"";
}

bool isDashed(Role role) {
    return role == Role::Reference || role == Role::MoveTarget || role == Role::AddTarget;
}

Model::Model(Size selection, Language uiLanguage) : Model(selection, uiLanguage, uiLanguage) {}

Model::Model(Size selection, Language uiLanguage, Language annotationLanguage)
    : selection_{std::max(0, selection.width), std::max(0, selection.height)},
      uiLanguage_(uiLanguage), annotationLanguage_(annotationLanguage) {}

bool Model::selectTool(Tool tool) {
    if (tool == tool_) return true;
    if (blocked()) return false;

    active_.reset();
    tool_ = tool;
    ++groupRevision_;
    return true;
}

bool Model::selectAddMode(AddMode mode) {
    if (tool_ == Tool::Add && addMode_ == mode) return true;
    if (blocked()) return false;

    active_.reset();
    tool_ = Tool::Add;
    addMode_ = mode;
    ++groupRevision_;
    return true;
}

bool Model::endGroup() {
    if (!active_ || incompleteGroup()) return false;

    active_.reset();
    ++groupRevision_;
    return true;
}

AddBoxResult Model::addBox(Rect box) {
    if (missingNote()) return {};

    if (box.left > box.right) std::swap(box.left, box.right);
    if (box.top > box.bottom) std::swap(box.top, box.bottom);
    box.left = std::clamp(box.left, 0, selection_.width);
    box.right = std::clamp(box.right, 0, selection_.width);
    box.top = std::clamp(box.top, 0, selection_.height);
    box.bottom = std::clamp(box.bottom, 0, selection_.height);
    if (box.width() == 0 || box.height() == 0) return {};

    const auto index = annotations_.size();
    const bool blankAdd = tool_ == Tool::Add && addMode_ == AddMode::Blank;
    const bool startsGroup = !active_ &&
        (tool_ == Tool::Reference || tool_ == Tool::Move || (tool_ == Tool::Add && !blankAdd));
    int number = annotations_.empty() ? 1 : annotations_.back().number + 1;
    if (active_) number = annotations_[active_->first].number;

    Role role = Role::Design;
    switch (tool_) {
        case Tool::Design: role = Role::Design; break;
        case Tool::Reference: role = startsGroup ? Role::Reference : Role::Modify; break;
        case Tool::Delete: role = Role::Delete; break;
        case Tool::Move: role = startsGroup ? Role::MoveSource : Role::MoveTarget; break;
        case Tool::Add: role = startsGroup ? Role::Reference : Role::AddTarget; break;
    }

    remember(index);
    annotations_.push_back({number, role, box, {}, std::nullopt});
    if (startsGroup) {
        active_ = ActiveGroup{index, tool_, false};
    } else if (active_) {
        if (tool_ == Tool::Reference) {
            active_->hasTarget = true;
        } else {
            active_.reset();
        }
    }

    return {true, blankAdd ? std::optional<std::size_t>{index} : std::nullopt};
}

bool Model::sharesNote(std::size_t index) const {
    const auto& annotation = annotations_[index];
    if (annotation.role == Role::Modify) return true;
    if (annotation.role != Role::Reference) return false;

    if (active_ && active_->first == index) return active_->tool == Tool::Reference;

    const auto next = index + 1;
    return next < annotations_.size() && annotations_[next].number == annotation.number &&
        annotations_[next].role == Role::Modify;
}

std::size_t Model::noteIndex(std::size_t index) const {
    if (!sharesNote(index)) return index;

    const int number = annotations_[index].number;
    auto first = index;
    while (first > 0 && annotations_[first - 1].number == number) --first;
    for (auto member = first; member < annotations_.size() &&
         annotations_[member].number == number; ++member) {
        if (!annotations_[member].note.empty()) return member;
    }
    return index;
}

const std::wstring& Model::noteFor(std::size_t index) const {
    static const std::wstring empty;
    return index < annotations_.size() ? annotations_[noteIndex(index)].note : empty;
}

bool Model::editNote(std::size_t index, std::wstring note) {
    if (index >= annotations_.size()) return false;

    if (std::all_of(note.begin(), note.end(), [](wchar_t ch) {
        return (ch >= L'\t' && ch <= L'\r') || ch == L' ' || ch == L'\u0085' ||
            ch == L'\u00a0' || ch == L'\u1680' || (ch >= L'\u2000' && ch <= L'\u200a') ||
            ch == L'\u2028' || ch == L'\u2029' || ch == L'\u202f' || ch == L'\u205f' ||
            ch == L'\u3000';
    })) {
        note.clear();
    }

    index = noteIndex(index);
    if (note == annotations_[index].note) return false;

    remember(index);
    annotations_[index].note = std::move(note);
    return true;
}

bool Model::moveLabel(std::size_t index, Point position) {
    if (index >= annotations_.size()) return false;

    position.x = std::clamp(position.x, 0, selection_.width - 1);
    position.y = std::clamp(position.y, 0, selection_.height - 1);
    const auto& current = annotations_[index].labelPosition;
    if (current && current->x == position.x && current->y == position.y) return false;

    remember(index);
    annotations_[index].labelPosition = position;
    return true;
}

void Model::remember(std::size_t index) {
    history_.push_back({index,
                        index < annotations_.size() ? std::optional<Annotation>{annotations_[index]}
                                                    : std::nullopt,
                        active_, groupRevision_});
}

bool Model::undo() {
    if (history_.empty()) return false;

    auto step = std::move(history_.back());
    history_.pop_back();
    if (step.previous) {
        annotations_[step.index] = std::move(*step.previous);
    } else {
        annotations_.pop_back();
    }

    // Keep tool switches and right-click closures unless undo removes a group's only target.
    const bool reopensIncompleteGroup = !step.previous && step.active && !step.active->hasTarget;
    if (step.groupRevision == groupRevision_ || reopensIncompleteGroup) {
        active_ = step.active;
    }
    if (reopensIncompleteGroup) {
        tool_ = active_->tool;
        if (tool_ == Tool::Add) addMode_ = AddMode::Reference;
    } else if (!step.previous && active_ && active_->first >= annotations_.size()) {
        active_.reset();
    }
    return true;
}

bool Model::missingNote() const {
    for (std::size_t index = 0; index < annotations_.size(); ++index) {
        const auto& annotation = annotations_[index];
        if (annotation.role != Role::AddTarget || !annotation.note.empty()) continue;

        const bool hasReference = index > 0 && annotations_[index - 1].number == annotation.number &&
            annotations_[index - 1].role == Role::Reference;
        if (!hasReference) return true;
    }
    return false;
}

bool Model::incompleteGroup() const {
    return active_ && !active_->hasTarget;
}

bool Model::canFinish() const {
    return selection_.width > 0 && selection_.height > 0 && !blocked();
}

const wchar_t* Model::hint() const {
    if (missingNote()) {
        // The label named in the Chinese hint must match the annotation language.
        if (uiLanguage_ == Language::SimplifiedChinese && annotationLanguage_ == Language::English) {
            return strings::MissingNoteEnglishLabel.in(uiLanguage_);
        }
        return strings::MissingNote.in(uiLanguage_);
    }

    switch (tool_) {
        case Tool::Design: return strings::SelectMismatch.in(uiLanguage_);
        case Tool::Reference:
            if (!active_) return strings::SelectReference.in(uiLanguage_);
            if (!active_->hasTarget) return strings::SelectModifyTarget.in(uiLanguage_);
            return strings::CompleteReferenceGroup.in(uiLanguage_);
        case Tool::Delete: return strings::SelectDelete.in(uiLanguage_);
        case Tool::Move:
            return (active_ ? strings::SelectMoveTarget : strings::SelectMoveSource).in(uiLanguage_);
        case Tool::Add:
            if (addMode_ == AddMode::Blank) return strings::SelectBlankAddTarget.in(uiLanguage_);
            return (active_ ? strings::SelectReferenceAddTarget : strings::SelectAddReference).in(uiLanguage_);
    }
    return L"";
}

}  // namespace imglable
