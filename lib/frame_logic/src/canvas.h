#pragma once
#include <cstdint>

// Draws into the panel's frame buffer (the ready-to-draw Crop format, see
// docs/api.md) in the coordinates of the Frame's current Orientation.
namespace canvas {

enum class Orientation { Landscape, Portrait };

// The panel's colour codes; each pixel is one nibble holding one of these.
enum class Colour : std::uint8_t {
    White = 0x0,
    Green = 0x2,
    Red = 0x6,
    Yellow = 0xB,
    Blue = 0xD,
    Black = 0xF,
};

class Canvas {
public:
    // frame is 192,000 bytes, borrowed for the Canvas's lifetime.
    Canvas(std::uint8_t* frame, Orientation orientation);

    // 800 × 480 in landscape, 480 × 800 in portrait.
    int width() const;
    int height() const;

    // Pixels outside the canvas are ignored (set) or read as White (get).
    void set(int x, int y, Colour colour);
    Colour get(int x, int y) const;
    void fillRect(int x, int y, int w, int h, Colour colour);

private:
    std::uint8_t* frame_;
    Orientation orientation_;
};

}  // namespace canvas
