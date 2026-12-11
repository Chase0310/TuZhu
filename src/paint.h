#pragma once

#include <windows.h>
#include <d2d1.h>

#include <memory>
#include <vector>

struct Frame;

namespace imglable {
class Model;
}

class Painter {
public:
    Painter();
    ~Painter();

    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // Cache a small edge-density map of the selected part of the frozen source.
    void setBackground(const Frame& frame, RECT selection);

    // Coordinates are relative to the selection, in physical pixels.
    bool layout(const imglable::Model& model, float scale);
    const std::vector<RECT>& labels() const;
    const std::vector<RECT>& markers() const;

    // The caller sets the selection origin and uses 96 DPI drawing coordinates.
    void draw(ID2D1RenderTarget* target, const imglable::Model& model);
    bool compose(Frame& cropped, const imglable::Model& model);

private:
    struct State;
    std::unique_ptr<State> state_;
    bool drawAnnotations(ID2D1RenderTarget* target, const imglable::Model& model);
};
