#pragma once
// TextCanvas's text on Linux: a free font of the system (or DQIV_FONT=file.ttf
// with DQIV_FONT_BOLD), rasterized by stb_truetype. Without one, no text.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

namespace pc {
struct TextFont {
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
    bool ready = false;

    explicit TextFont(bool bold) {
        const char* chosen = std::getenv(bold ? "DQIV_FONT_BOLD" : "DQIV_FONT");
        const char* regularFonts[] = {"/usr/share/fonts/TTF/DejaVuSans.ttf",
                                      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                      "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
                                      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                                      "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                                      "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf"};
        const char* boldFonts[] = {"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
                                   "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                                   "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
                                   "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
                                   "/usr/share/fonts/noto/NotoSans-Bold.ttf",
                                   "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf"};
        if (chosen && load(chosen)) {
            return;
        }
        for (const char* path : bold ? boldFonts : regularFonts) {
            if (load(path)) {
                return;
            }
        }
        std::fprintf(stderr, "No font found for the interface text (set DQIV_FONT)\n");
    }

    bool load(const char* path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            return false;
        }
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        ready = !bytes.empty() && stbtt_InitFont(&info, bytes.data(), stbtt_GetFontOffsetForIndex(bytes.data(), 0));
        return ready;
    }
};

inline std::vector<int> codePoints(std::string_view utf8) {
    std::vector<int> result;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto first = static_cast<unsigned char>(utf8[i++]);
        const int extra = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc0 ? 1 : 0;
        int point = extra ? first & (0x3f >> extra) : first;
        for (int n = 0; n < extra && i < utf8.size(); ++n) {
            point = (point << 6) | (utf8[i++] & 0x3f);
        }
        result.push_back(point);
    }
    return result;
}

// One line, `size` pixels tall from y, aligned in [x, x+boxWidth) and cut with
// an ellipsis when longer. plot(column, row, coverage) receives its pixels.
template <typename Plot>
void drawText(std::string_view utf8, int size, bool bold, int align, int x, int y, int boxWidth, Plot plot) {
    static const TextFont regularFont(false), boldFont(true);
    const auto& font = bold ? boldFont : regularFont;
    auto points = codePoints(utf8);
    if (!font.ready || points.empty()) {
        return;
    }
    // As CreateFontW(-size): the em square is `size` pixels.
    const float scale = stbtt_ScaleForMappingEmToPixels(&font.info, float(size));
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&font.info, &ascent, &descent, &gap);
    const auto advance = [&](std::size_t i) {
        int width = 0, bearing = 0;
        stbtt_GetCodepointHMetrics(&font.info, points[i], &width, &bearing);
        if (i + 1 < points.size()) {
            width += stbtt_GetCodepointKernAdvance(&font.info, points[i], points[i + 1]);
        }
        return width * scale;
    };
    const auto measure = [&] {
        float width = 0;
        for (std::size_t i = 0; i < points.size(); ++i) {
            width += advance(i);
        }
        return width;
    };
    float width = measure();
    if (width > boxWidth) {
        points.push_back(0x2026);
        while (points.size() > 1 && (width = measure()) > boxWidth) {
            points.erase(points.end() - 2);
        }
    }
    float pen = float(x) + (align == 1 ? (boxWidth - width) / 2 : align == 2 ? boxWidth - width : 0);
    const int baseline = y + int(std::lround(ascent * scale));
    std::vector<unsigned char> glyph;
    for (std::size_t i = 0; i < points.size(); ++i) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        const float shift = pen - std::floor(pen);
        stbtt_GetCodepointBitmapBoxSubpixel(&font.info, points[i], scale, scale, shift, 0, &x0, &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0) {
            glyph.assign(std::size_t(w) * h, 0);
            stbtt_MakeCodepointBitmapSubpixel(&font.info, glyph.data(), w, h, w, scale, scale, shift, 0,
                                              points[i]);
            for (int row = 0; row < h; ++row) {
                for (int column = 0; column < w; ++column) {
                    plot(int(std::floor(pen)) + x0 + column, baseline + y0 + row, glyph[std::size_t(row) * w + column]);
                }
            }
        }
        pen += advance(i);
    }
}
} // namespace pc
