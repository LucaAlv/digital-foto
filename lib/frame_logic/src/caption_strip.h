#pragma once
#include <string>
#include "canvas.h"
#include "bitmap_font.h"

// The Caption Strip: the white band along the bottom of the shown Photo with
// the Family Member's name and the Caption.
namespace caption_strip {

// The strip's text, e.g. "Von Luca · Weihnachten zu Hause", or "Von Luca"
// without a Caption. Strings are UTF-8.
std::string text(const std::string& from, const std::string& caption);

// Height of the band in pixels, in either Orientation.
constexpr int kHeight = 56;

// The text, cut at a character and ended with "…" if it is wider than
// maxWidth pixels in this font.
std::string fit(const bitmap_font::Font& font, const std::string& text, int maxWidth);

// Paints the band white over the bottom of the Crop, then the text in black
// from the left. A notice ("WLAN weg", say) goes in red at the right, and the
// text is cut to leave room for it. Either may be empty.
void draw(canvas::Canvas& canvas, const bitmap_font::Font& font, const std::string& text,
          const std::string& notice);

}  // namespace caption_strip
