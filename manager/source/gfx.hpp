// Small software renderer for the GUI: a 1280x720 RGBA back buffer copied to the console's
// framebuffer, rectangles with rounded corners, images with alpha, and text through FreeType
// with the console's shared font (Nintendo's standard font and its button glyphs).
#pragma once

#include <switch.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace gfx {

constexpr int W = 1280, H = 720;

inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)a << 24);
}

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;   // RGBA
    bool ok() const { return w > 0 && h > 0; }
};

class Renderer {
public:
    bool init() {
        NWindow* win = nwindowGetDefault();
        if (R_FAILED(framebufferCreate(&m_fb, win, W, H, PIXEL_FORMAT_RGBA_8888, 2))) return false;
        framebufferMakeLinear(&m_fb);
        m_buf.assign(W * H, 0);
        if (FT_Init_FreeType(&m_ft)) return false;
        // the console's fonts; DejaVu from the SD card if the shared font is missing
        if (R_SUCCEEDED(plInitialize(PlServiceType_User))) {
            m_pl = true;
            PlFontData std{}, ext{};
            if (R_SUCCEEDED(plGetSharedFontByType(&std, PlSharedFontType_Standard)))
                FT_New_Memory_Face(m_ft, (const FT_Byte*)std.address, std.size, 0, &m_face);
            if (R_SUCCEEDED(plGetSharedFontByType(&ext, PlSharedFontType_NintendoExt)))
                FT_New_Memory_Face(m_ft, (const FT_Byte*)ext.address, ext.size, 0, &m_ext);
        }
        if (!m_face) FT_New_Face(m_ft, "sdmc:/switch/nx2-amiibo/font.ttf", 0, &m_face);
        return true;
    }

    void exit() {
        if (m_face) FT_Done_Face(m_face);
        if (m_ext) FT_Done_Face(m_ext);
        FT_Done_FreeType(m_ft);
        if (m_pl) plExit();
        framebufferClose(&m_fb);
    }

    void present() {
        u32 stride = 0;
        u8* dst = (u8*)framebufferBegin(&m_fb, &stride);
        for (int y = 0; y < H; y++) std::memcpy(dst + y * stride, &m_buf[y * W], W * 4);
        framebufferEnd(&m_fb);
    }

    void clear(uint32_t c) { std::fill(m_buf.begin(), m_buf.end(), c); }
    /// The whole back buffer from a prepared picture (a background)
    void blit(const std::vector<uint32_t>& b) { if (b.size() == m_buf.size()) std::memcpy(m_buf.data(), b.data(), b.size() * 4); }
    std::vector<uint32_t>& buffer() { return m_buf; }

    /// Filled circle, antialiased
    void circle(int cx, int cy, int r, uint32_t c) { rect(cx - r, cy - r, 2 * r, 2 * r, c, r); }

    /// Ring of thickness t (outer radius r), antialiased
    void ring(int cx, int cy, int r, int t, uint32_t c) {
        for (int y = cy - r - 1; y <= cy + r + 1; y++) {
            if (y < m_cy0 || y >= m_cy1) continue;
            for (int x = cx - r - 1; x <= cx + r + 1; x++) {
                const float d = std::sqrt((float)((x - cx) * (x - cx) + (y - cy) * (y - cy)));
                const float out = d - (float)r, in = (float)(r - t) - d;
                const float e = std::max(out, in);
                if (e >= 0.5f) continue;
                blend(x, y, c, e <= -0.5f ? 255 : (int)((0.5f - e) * 255));
            }
        }
    }

    /// Image drawn inside a circle of radius r (cut to the circle)
    void imageRound(const Image& im, int cx, int cy, int r) {
        if (!im.ok()) return;
        const int s = 2 * r;
        const float sc = std::min((float)s / im.w, (float)s / im.h);
        const int dw = std::max(1, (int)(im.w * sc)), dh = std::max(1, (int)(im.h * sc));
        const int ox = cx - dw / 2, oy = cy - dh / 2;
        for (int j = 0; j < dh; j++) {
            const int sy = std::min(im.h - 1, (int)(j / sc));
            for (int i = 0; i < dw; i++) {
                const int x = ox + i, y = oy + j;
                if ((x - cx) * (x - cx) + (y - cy) * (y - cy) > r * r) continue;
                const uint32_t p = im.px[sy * im.w + std::min(im.w - 1, (int)(i / sc))];
                blend(x, y, p | 0xff000000, (int)(p >> 24));
            }
        }
    }

    void setClip(int x, int y, int w, int h) { m_cx0 = std::max(0, x); m_cy0 = std::max(0, y); m_cx1 = std::min(W, x + w); m_cy1 = std::min(H, y + h); }
    void resetClip() { m_cx0 = 0; m_cy0 = 0; m_cx1 = W; m_cy1 = H; }

    void blend(int x, int y, uint32_t c, int alpha) {
        if (x < m_cx0 || y < m_cy0 || x >= m_cx1 || y >= m_cy1 || alpha <= 0) return;
        uint32_t& d = m_buf[y * W + x];
        const int a = alpha * (int)(c >> 24) / 255;
        if (a >= 255) { d = c | 0xff000000; return; }
        const int r = ((c & 0xff) * a + (d & 0xff) * (255 - a)) / 255;
        const int g = (((c >> 8) & 0xff) * a + ((d >> 8) & 0xff) * (255 - a)) / 255;
        const int b = (((c >> 16) & 0xff) * a + ((d >> 16) & 0xff) * (255 - a)) / 255;
        d = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xff000000;
    }

    /// Filled rectangle with rounded corners (radius r), antialiased edges
    void rect(int x, int y, int w, int h, uint32_t c, int r = 0) {
        for (int j = 0; j < h; j++) {
            const int py = y + j;
            if (py < m_cy0 || py >= m_cy1) continue;
            for (int i = 0; i < w; i++) {
                int cov = 255;
                if (r > 0) {
                    const int dx = i < r ? r - i : (i >= w - r ? i - (w - r - 1) : 0);
                    const int dy = j < r ? r - j : (j >= h - r ? j - (h - r - 1) : 0);
                    if (dx && dy) {
                        const float d = std::sqrt((float)(dx * dx + dy * dy)) - (float)r;
                        if (d >= 0.5f) continue;
                        cov = d <= -0.5f ? 255 : (int)((0.5f - d) * 255);
                    }
                }
                blend(x + i, py, c, cov);
            }
        }
    }

    /// Rounded outline of thickness t
    void frame(int x, int y, int w, int h, uint32_t c, int t, int r) {
        rect(x, y, w, t, c);
        rect(x, y + h - t, w, t, c);
        rect(x, y + t, t, h - 2 * t, c);
        rect(x + w - t, y + t, t, h - 2 * t, c);
        (void)r;
    }

    /// Image scaled to fit (w x h), centered, keeping its aspect ratio
    void image(const Image& im, int x, int y, int w, int h) {
        if (!im.ok()) return;
        const float s = std::min((float)w / im.w, (float)h / im.h);
        const int dw = std::max(1, (int)(im.w * s)), dh = std::max(1, (int)(im.h * s));
        const int ox = x + (w - dw) / 2, oy = y + (h - dh) / 2;
        for (int j = 0; j < dh; j++) {
            const int sy = std::min(im.h - 1, (int)(j / s));
            for (int i = 0; i < dw; i++) {
                const int sx = std::min(im.w - 1, (int)(i / s));
                const uint32_t p = im.px[sy * im.w + sx];
                blend(ox + i, oy + j, p | 0xff000000, (int)(p >> 24));
            }
        }
    }

    /// Width of a UTF-8 string at pixel size px
    int textWidth(const std::string& s, int px) {
        int w = 0;
        for (uint32_t cp : decode(s)) w += glyph(cp, px).adv;
        return w;
    }

    /// Draws UTF-8 text with its top at y; clipped to maxW with "..." when given
    int text(const std::string& s, int x, int y, int px, uint32_t c, int maxW = 0) {
        std::vector<uint32_t> cps = decode(s);
        if (maxW > 0 && textWidth(s, px) > maxW) {
            const int dots = glyph('.', px).adv * 3;
            int w = 0;
            size_t n = 0;
            while (n < cps.size() && w + glyph(cps[n], px).adv + dots <= maxW) w += glyph(cps[n++], px).adv;
            cps.resize(n);
            cps.push_back('.'); cps.push_back('.'); cps.push_back('.');
        }
        const int base = y + px * 4 / 5;
        int pen = x;
        for (uint32_t cp : cps) {
            const Glyph& g = glyph(cp, px);
            for (int j = 0; j < g.h; j++)
                for (int i = 0; i < g.w; i++)
                    blend(pen + g.left + i, base - g.top + j, c, g.bmp[j * g.w + i]);
            pen += g.adv;
        }
        return pen - x;
    }

    void textCentered(const std::string& s, int cx, int y, int px, uint32_t c, int maxW = 0) {
        const int w = std::min(maxW > 0 ? maxW : 100000, textWidth(s, px));
        text(s, cx - w / 2, y, px, c, maxW);
    }

private:
    struct Glyph {
        int w = 0, h = 0, left = 0, top = 0, adv = 0;
        std::vector<uint8_t> bmp;
    };

    static std::vector<uint32_t> decode(const std::string& s) {
        std::vector<uint32_t> out;
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = s[i];
            uint32_t cp = c;
            int n = 0;
            if (c >= 0xF0) { cp = c & 7; n = 3; }
            else if (c >= 0xE0) { cp = c & 15; n = 2; }
            else if (c >= 0xC0) { cp = c & 31; n = 1; }
            i++;
            for (int k = 0; k < n && i < s.size(); k++, i++) cp = (cp << 6) | (s[i] & 0x3f);
            out.push_back(cp);
        }
        return out;
    }

    const Glyph& glyph(uint32_t cp, int px) {
        const uint64_t key = ((uint64_t)px << 32) | cp;
        auto it = m_glyphs.find(key);
        if (it != m_glyphs.end()) return it->second;
        Glyph g;
        FT_Face face = m_face;
        if (m_ext && (cp >= 0xE000 && cp <= 0xF8FF)) face = m_ext;
        if (face && FT_Get_Char_Index(face, cp) == 0 && m_ext && face != m_ext && FT_Get_Char_Index(m_ext, cp)) face = m_ext;
        if (face) {
            FT_Set_Pixel_Sizes(face, 0, px);
            if (!FT_Load_Char(face, cp, FT_LOAD_RENDER)) {
                FT_GlyphSlot s = face->glyph;
                g.w = s->bitmap.width;
                g.h = s->bitmap.rows;
                g.left = s->bitmap_left;
                g.top = s->bitmap_top;
                g.adv = (int)(s->advance.x >> 6);
                g.bmp.resize(g.w * g.h);
                for (int j = 0; j < g.h; j++) std::memcpy(&g.bmp[j * g.w], s->bitmap.buffer + j * s->bitmap.pitch, g.w);
            }
        }
        return m_glyphs.emplace(key, std::move(g)).first->second;
    }

    Framebuffer m_fb{};
    std::vector<uint32_t> m_buf;
    FT_Library m_ft = nullptr;
    FT_Face m_face = nullptr, m_ext = nullptr;
    bool m_pl = false;
    int m_cx0 = 0, m_cy0 = 0, m_cx1 = W, m_cy1 = H;
    std::map<uint64_t, Glyph> m_glyphs;
};

}  // namespace gfx
