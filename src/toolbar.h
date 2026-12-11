#pragma once

#include "localization.h"

#include <windows.h>

#include <array>
#include <string>

struct ID2D1RenderTarget;

namespace imglable {
class Model;
}

enum class Action { None, Design, Reference, Delete, Move, Add, Undo, Finish, BlankAdd, ReferenceAdd, Panel };

class Toolbar {
public:
    void layout(RECT monitor, RECT selection, float scale, bool adding,
                imglable::Language language = imglable::Language::SimplifiedChinese);
    void shift(int dx, int dy);
    Action hit(POINT pt) const;
    RECT button(Action action) const;
    void draw(ID2D1RenderTarget* target, const imglable::Model& model, Action hover,
              const std::wstring& hint, bool error);

private:
    void translate(LONG dx, LONG dy);

    RECT monitor_{};
    RECT selection_{};
    RECT panel_{};
    RECT hint_{};
    RECT modes_{};
    std::array<RECT, 9> buttons_{};
    imglable::Language language_ = imglable::Language::SimplifiedChinese;
    float scale_ = 1.0f;
    bool hasLayout_ = false;
    bool adding_ = false;
    bool shifted_ = false;
};
