#include "bitmap_font.h"

namespace bitmap_font {

namespace {
// Decodes one UTF-8 character starting at i and moves i past it. A malformed
// sequence decodes to U+FFFD, which no font here has, so it is skipped.
char32_t nextCodepoint(const std::string& s, std::size_t& i) {
    auto byte = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    unsigned char lead = byte(i);
    int extra = lead < 0x80 ? 0 : (lead >> 5) == 0x6 ? 1 : (lead >> 4) == 0xE ? 2
              : (lead >> 3) == 0x1E ? 3 : -1;
    if (extra < 0 || i + extra >= s.size()) {  // stray byte, or cut off at the end
        ++i;
        return 0xFFFD;
    }
    char32_t cp = extra == 0 ? lead : lead & (0x3F >> extra);
    for (int k = 1; k <= extra; ++k) {
        unsigned char next = byte(i + k);
        if ((next & 0xC0) != 0x80) {
            i += k;
            return 0xFFFD;
        }
        cp = (cp << 6) | (next & 0x3F);
    }
    i += extra + 1;
    return cp;
}
}  // namespace

const Glyph* find(const Font& font, char32_t codepoint) {
    int lo = 0;
    int hi = font.glyphCount - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        char32_t at = font.glyphs[mid].codepoint;
        if (at == codepoint) return &font.glyphs[mid];
        if (at < codepoint) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

int textWidth(const Font& font, const std::string& utf8) {
    int width = 0;
    for (std::size_t i = 0; i < utf8.size();) {
        if (const Glyph* g = find(font, nextCodepoint(utf8, i))) width += g->advance;
    }
    return width;
}

std::string drawable(const Font& font, const std::string& utf8) {
    std::string kept;
    for (std::size_t i = 0; i < utf8.size();) {
        std::size_t start = i;
        if (find(font, nextCodepoint(utf8, i))) kept.append(utf8, start, i - start);
    }
    return kept;
}

void drawText(canvas::Canvas& canvas, const Font& font, int x, int baseline,
              const std::string& utf8, canvas::Colour colour) {
    for (std::size_t i = 0; i < utf8.size();) {
        const Glyph* g = find(font, nextCodepoint(utf8, i));
        if (!g) continue;
        const std::uint8_t* bits = font.bitmap + g->bitmapOffset;
        int bytesPerRow = (g->width + 7) / 8;
        for (int row = 0; row < g->height; ++row) {
            for (int col = 0; col < g->width; ++col) {
                if (bits[row * bytesPerRow + col / 8] & (0x80 >> (col % 8))) {
                    canvas.set(x + g->left + col, baseline - g->top + row, colour);
                }
            }
        }
        x += g->advance;
    }
}

}  // namespace bitmap_font
