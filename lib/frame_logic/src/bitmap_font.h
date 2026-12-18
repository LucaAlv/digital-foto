#pragma once
#include <cstdint>
#include <string>
#include "canvas.h"

// Bitmap fonts for the Caption Strip. Fonts are generated from a TTF by
// tools/make_font.py; text is UTF-8.
namespace bitmap_font {

struct Glyph {
    char32_t codepoint;
    std::uint32_t bitmapOffset;  // into Font::bitmap
    std::uint8_t width;          // of the bitmap, in pixels
    std::uint8_t height;
    std::int8_t left;            // from the pen position to the bitmap's left edge
    std::int8_t top;             // from the baseline up to the bitmap's top row
    std::uint8_t advance;        // from this pen position to the next
};

// Each glyph's bitmap is `height` rows of ceil(width / 8) bytes, one bit per
// pixel, most significant bit leftmost; a set bit is ink.
struct Font {
    const std::uint8_t* bitmap;
    const Glyph* glyphs;  // sorted by codepoint
    std::uint16_t glyphCount;
    std::uint8_t ascent;   // pixels above the baseline
    std::uint8_t descent;  // pixels below the baseline
};

// The glyph for a character, or nullptr if the font lacks it.
const Glyph* find(const Font& font, char32_t codepoint);

// Characters the font lacks (emoji, say) take no space and are not drawn.
int textWidth(const Font& font, const std::string& utf8);

// The text without the characters the font lacks.
std::string drawable(const Font& font, const std::string& utf8);

// Draws with the pen starting at x on the given baseline.
void drawText(canvas::Canvas& canvas, const Font& font, int x, int baseline,
              const std::string& utf8, canvas::Colour colour);

}  // namespace bitmap_font
