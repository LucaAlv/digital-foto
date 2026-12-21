#include "caption_strip.h"
#include <algorithm>
#include "strip_font.h"

namespace caption_strip {

namespace {
constexpr int kMargin = 16;  // left and right, and between text and notice
constexpr int kModulePixels = 5;
constexpr int kQuietZone = 4 * kModulePixels;  // white around a QR code
const std::string kEllipsis = "\u2026";

std::string trimmed(const std::string& s) {
    auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) return "";
    auto last = s.find_last_not_of(' ');
    return s.substr(first, last - first + 1);
}
}  // namespace

std::string text(const bitmap_font::Font& font, const std::string& from,
                 const std::string& caption) {
    std::string name = trimmed(bitmap_font::drawable(font, from));
    std::string c = trimmed(bitmap_font::drawable(font, caption));
    if (name.empty()) return c;
    return "Von " + name + (c.empty() ? "" : " · " + c);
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
    std::string shownNotice = fit(font, notice, canvas.width() - 2 * kMargin);
    int noticeWidth = bitmap_font::textWidth(font, shownNotice);
    if (noticeWidth > 0) {
        int noticeX = canvas.width() - kMargin - noticeWidth;
        bitmap_font::drawText(canvas, font, noticeX, baseline, shownNotice, canvas::Colour::Red);
        textEnd = noticeX - kMargin;
    }
    bitmap_font::drawText(canvas, font, kMargin, baseline, fit(font, text, textEnd - kMargin),
                   canvas::Colour::Black);
}

void drawQr(canvas::Canvas& canvas, const std::vector<bool>& modules, int size,
            const std::vector<std::string>& lines) {
    const bitmap_font::Font& font = bitmap_font::kStripFont;
    const int lineHeight = font.ascent + font.descent;
    const int codeSize = size * kModulePixels + 2 * kQuietZone;
    int width = codeSize;
    for (const std::string& line : lines) {
        width = std::max(width, bitmap_font::textWidth(font, line) + 2 * kQuietZone);
    }
    const int height =
        codeSize + (lines.empty() ? 0 : static_cast<int>(lines.size()) * lineHeight + kQuietZone);
    const int left = canvas.width() - width;
    const int top = canvas.height() - kHeight - height;
    canvas.fillRect(left, top, width, height, canvas::Colour::White);

    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column) {
            if (!modules[row * size + column]) continue;
            canvas.fillRect(left + kQuietZone + column * kModulePixels,
                            top + kQuietZone + row * kModulePixels, kModulePixels, kModulePixels,
                            canvas::Colour::Black);
        }
    }
    int baseline = top + codeSize + font.ascent;
    for (const std::string& line : lines) {
        bitmap_font::drawText(canvas, font, left + kQuietZone, baseline, line,
                              canvas::Colour::Black);
        baseline += lineHeight;
    }
}

}  // namespace caption_strip
