#pragma once
#include <string>
#include <vector>
#include "canvas.h"
#include "bitmap_font.h"

// The Caption Strip: the white band along the bottom of the shown Photo with
// the Family Member's name and the Caption.
namespace caption_strip {

// The strip's text, e.g. "Von Luca · Weihnachten zu Hause", or "Von Luca"
// without a Caption. Strings are UTF-8. Characters the font lacks are left out,
// so a Caption of only emoji counts as none; a name of only emoji leaves just
// the Caption.
std::string text(const bitmap_font::Font& font, const std::string& from,
                 const std::string& caption);

// Height of the band in pixels, in either Orientation.
constexpr int kHeight = 56;

// The text, cut at a character and ended with "…" if it is wider than
// maxWidth pixels in this font.
std::string fit(const bitmap_font::Font& font, const std::string& text, int maxWidth);

// Paints the band white over the bottom of the Crop, then the text in black
// from the left. A notice ("WLAN weg", say) goes in red at the right, cut if it
// is wider than the strip, and the text is cut to leave room for it. Either may
// be empty. If the battery is low, a red battery icon stands at the right margin,
// and the notice and the text make room for it.
void draw(canvas::Canvas& canvas, const bitmap_font::Font& font, const std::string& text,
          const std::string& notice, bool batteryLow = false);

// Paints a white panel at the right, on top of the band: a QR code and, under
// it, lines of text for those who can't scan it. modules: the code row by row,
// size x size, true for black; none if size is 0. 29 x 29 modules and four short
// lines fit in both Orientations.
void drawQr(canvas::Canvas& canvas, const std::vector<bool>& modules, int size,
            const std::vector<std::string>& lines);

}  // namespace caption_strip
