#include "caption_strip.h"

namespace caption_strip {

namespace {
constexpr int kMargin = 16;  // left and right, and between text and notice
const std::string kEllipsis = "\u2026";

std::string trimmed(const std::string& s) {
    auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) return "";
    auto last = s.find_last_not_of(' ');
    return s.substr(first, last - first + 1);
}
}  // namespace

std::string text(const std::string& from, const std::string& caption) {
    std::string line = "Von " + trimmed(from);
    std::string c = trimmed(caption);
    if (!c.empty()) line += " · " + c;
    return line;
}

std::string fit(const bitmap_font::Font& font, const std::string& text, int maxWidth) {
    if (bitmap_font::textWidth(font, text) <= maxWidth) return text;
    int room = maxWidth - bitmap_font::textWidth(font, kEllipsis);
    if (room < 0) return "";
    // One pass from the left, a whole UTF-8 character at a time: cut after the
    // last character that still fits, so the cut never ends in a space.
    std::size_t cut = 0;
    int width = 0;
    for (std::size_t start = 0; start < text.size();) {
        std::size_t end = start + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) ++end;
        width += bitmap_font::textWidth(font, text.substr(start, end - start));
        if (width > room) break;
        if (text[start] != ' ') cut = end;
        start = end;
    }
    return text.substr(0, cut) + kEllipsis;
}

void draw(canvas::Canvas& canvas, const bitmap_font::Font& font, const std::string& text,
          const std::string& notice) {
    int top = canvas.height() - kHeight;
    canvas.fillRect(0, top, canvas.width(), kHeight, canvas::Colour::White);
    int baseline = top + (kHeight + font.ascent - font.descent) / 2;

    int textEnd = canvas.width() - kMargin;
    int noticeWidth = bitmap_font::textWidth(font, notice);
    if (noticeWidth > 0) {
        int noticeX = canvas.width() - kMargin - noticeWidth;
        bitmap_font::drawText(canvas, font, noticeX, baseline, notice, canvas::Colour::Red);
        textEnd = noticeX - kMargin;
    }
    bitmap_font::drawText(canvas, font, kMargin, baseline, fit(font, text, textEnd - kMargin),
                   canvas::Colour::Black);
}

}  // namespace caption_strip
