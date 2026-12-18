#include "canvas.h"
#include "crop_format.h"

namespace canvas {

namespace {
constexpr int kPanelWidth = crop_format::kWidth;
constexpr int kPanelHeight = crop_format::kHeight;
constexpr int kBytesPerRow = kPanelWidth / 2;

struct PanelPoint {
    int x;
    int y;
};

// A portrait canvas is turned clockwise onto the panel, the same rule as
// portraitIndex() in the Upload Page's prepare.js.
PanelPoint toPanel(Orientation orientation, int x, int y) {
    if (orientation == Orientation::Landscape) return {x, y};
    return {kPanelWidth - 1 - y, x};
}
}  // namespace

Canvas::Canvas(std::uint8_t* frame, Orientation orientation)
    : frame_(frame), orientation_(orientation) {}

int Canvas::width() const {
    return orientation_ == Orientation::Landscape ? kPanelWidth : kPanelHeight;
}

int Canvas::height() const {
    return orientation_ == Orientation::Landscape ? kPanelHeight : kPanelWidth;
}

void Canvas::set(int x, int y, Colour colour) {
    if (x < 0 || y < 0 || x >= width() || y >= height()) return;
    PanelPoint p = toPanel(orientation_, x, y);
    std::uint8_t& byte = frame_[p.y * kBytesPerRow + p.x / 2];
    auto code = static_cast<std::uint8_t>(colour);
    if (p.x % 2 == 0) {
        byte = static_cast<std::uint8_t>((byte & 0x0F) | (code << 4));
    } else {
        byte = static_cast<std::uint8_t>((byte & 0xF0) | code);
    }
}

Colour Canvas::get(int x, int y) const {
    if (x < 0 || y < 0 || x >= width() || y >= height()) return Colour::White;
    PanelPoint p = toPanel(orientation_, x, y);
    std::uint8_t byte = frame_[p.y * kBytesPerRow + p.x / 2];
    return static_cast<Colour>(p.x % 2 == 0 ? byte >> 4 : byte & 0x0F);
}

void Canvas::fillRect(int x, int y, int w, int h, Colour colour) {
    for (int row = y; row < y + h; ++row) {
        for (int col = x; col < x + w; ++col) set(col, row, colour);
    }
}

}  // namespace canvas
