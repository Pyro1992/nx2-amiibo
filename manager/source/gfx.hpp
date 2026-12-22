// Small software renderer for the GUI. Layout works in 1280x720 units (W, H); the back buffer
// is 1920x1080 (PW, PH; scale S = 1.5), so text and pictures are drawn at the screen's real
// resolution on Switch 2 (and docked) instead of being blown up by the system. Copied to the console's
// framebuffer; pictures are filtered (bilinear),  rectangles with rounded corners, images with alpha, and text through FreeType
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
#include <functional>

namespace gfx {

constexpr int W = 1280, H = 720;        // layout units
constexpr int PW = 1920, PH = 1080;     // pixels
constexpr float S = 1.5f;

inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)a << 24);
}

/// Waits out the rest of a 60 Hz frame (instead of a fixed 16 ms on top of the drawing time)
inline u64 g_frameStart = 0;   // tick after pace(): the start of the next frame's work (FPS display)
inline void pace() {
    static u64 last = 0;
    const u64 period = armNsToTicks(16'666'667);
    const u64 now = armGetSystemTick();
    if (last && now - last < period) svcSleepThread(armTicksToNs(period - (now - last)));
    last = armGetSystemTick();
    g_frameStart = last;
}

/// Runs fn(y0, y1) over [Y0, Y1] split into bands on the app's CPU cores (persistent helper threads, the
/// calling thread takes a band too). Bands must not depend on each other (each writes only its own rows).
/// libounce's own threads and locks (std::thread aborted the app on the console); if a helper cannot be made,
/// everything runs on the calling thread.
class Rows {
public:
    void run(int Y0, int Y1, const std::function<void(int, int)>& fn) {
        if (Y1 < Y0) return;
        start();
        const int rows = Y1 - Y0 + 1;
        if (m_workers == 0 || rows < 64) { fn(Y0, Y1); return; }
        mutexLock(&m_mutex);
        m_fn = &fn, m_y0 = Y0, m_rows = rows, m_parts = m_workers + 1, m_pending = m_workers;
        m_gen++;
        condvarWakeAll(&m_go);
        mutexUnlock(&m_mutex);
        band(0, fn);   // band 0 here
        mutexLock(&m_mutex);
        while (m_pending != 0) condvarWait(&m_done, &m_mutex);
        m_fn = nullptr;
        mutexUnlock(&m_mutex);
    }

private:
    struct Worker { Rows* self; int part; Thread thread; };
    void band(int part, const std::function<void(int, int)>& fn) {
        // interleaved bands of 16 rows: the card and glows sit in the middle, an even split by halves would not be
        for (int b = part * 16; b < m_rows; b += m_parts * 16) fn(m_y0 + b, m_y0 + std::min(m_rows, b + 16) - 1);
    }
    static void entry(void* arg) {
        Worker* w = static_cast<Worker*>(arg);
        Rows* r = w->self;
        u64 seen = 0;
        for (;;) {
            mutexLock(&r->m_mutex);
            while (r->m_gen == seen) condvarWait(&r->m_go, &r->m_mutex);
            seen = r->m_gen;
            const std::function<void(int, int)>* fn = r->m_fn;
            mutexUnlock(&r->m_mutex);
            if (fn) r->band(w->part, *fn);
            mutexLock(&r->m_mutex);
            if (--r->m_pending == 0) condvarWakeOne(&r->m_done);
            mutexUnlock(&r->m_mutex);
        }
    }
    void start() {
        if (m_started) return;
        m_started = true;
        mutexInit(&m_mutex);
        condvarInit(&m_go);
        condvarInit(&m_done);
        u64 mask = 0;
        if (R_FAILED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) return;
        s32 prio = 0x2C;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        const int self = (int)svcGetCurrentProcessorNumber();
        for (int core = 0; core < 64 && m_workers < 3; core++) {
            if (!(mask & (1ull << core)) || core == self) continue;
            Worker& w = m_pool[m_workers];
            w.self = this, w.part = m_workers + 1;
            if (R_FAILED(threadCreate(&w.thread, entry, &w, nullptr, 0x10000, prio, core))) break;
            if (R_FAILED(threadStart(&w.thread))) { threadClose(&w.thread); break; }
            m_workers++;
        }
    }
    bool m_started = false;
    int m_workers = 0;
    Worker m_pool[3]{};
    Mutex m_mutex;
    CondVar m_go, m_done;
    u64 m_gen = 0;
    const std::function<void(int, int)>* m_fn = nullptr;
    int m_y0 = 0, m_rows = 0, m_parts = 1, m_pending = 0;
};
inline Rows g_rows;

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;   // RGBA
    bool ok() const { return w > 0 && h > 0; }
    // The picture filtered to the size it was last drawn at (Renderer::drawImage): drawn again at
    // that size, it is only copied, not filtered again each frame.
    mutable int cw = 0, ch = 0;
    mutable const uint32_t* csrc = nullptr;   // px.data() it was made from
    mutable std::vector<uint32_t> cpx;        // RGBA, straight alpha
};

class Renderer {
public:
    bool init() {
        NWindow* win = nwindowGetDefault();
        if (R_FAILED(framebufferCreate(&m_fb, win, PW, PH, PIXEL_FORMAT_RGBA_8888, 2))) return false;
        framebufferMakeLinear(&m_fb);
        m_buf.assign(PW * PH, 0);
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

    /// Settings: FPS, frame time (average and worst of the last second) and draw time over every page
    bool showFps = false;

    void present() {
        if (showFps) drawFps();
        u32 stride = 0;
        u8* dst = (u8*)framebufferBegin(&m_fb, &stride);
        for (int y = 0; y < PH; y++) std::memcpy(dst + y * stride, &m_buf[y * PW], PW * 4);
        framebufferEnd(&m_fb);
    }

    void clear(uint32_t c) { std::fill(m_buf.begin(), m_buf.end(), c); }
    /// The whole back buffer from a prepared picture (a background)
    void blit(const std::vector<uint32_t>& b) { if (b.size() == m_buf.size()) std::memcpy(m_buf.data(), b.data(), b.size() * 4); }
    std::vector<uint32_t>& buffer() { return m_buf; }

    /// Filled circle, antialiased
    void circle(float cx, float cy, float r, uint32_t c) { rect(cx - r, cy - r, 2 * r, 2 * r, c, r); }

    /// Ring of thickness t (outer radius r), antialiased
    void ring(float cx, float cy, float r, float t, uint32_t c) {
        const float X = cx * S, Y = cy * S, R = r * S, T = t * S;
        for (int y = (int)(Y - R - 1); y <= (int)(Y + R + 1); y++) {
            if (y < m_cy0 || y >= m_cy1) continue;
            for (int x = (int)(X - R - 1); x <= (int)(X + R + 1); x++) {
                const float d = std::sqrt((x + 0.5f - X) * (x + 0.5f - X) + (y + 0.5f - Y) * (y + 0.5f - Y));
                const float e = std::max(d - R, (R - T) - d);
                if (e >= 0.5f) continue;
                blendP(x, y, c, e <= -0.5f ? 255 : (int)((0.5f - e) * 255));
            }
        }
    }

    /// Thick line with round ends, antialiased (layout units)
    void line(float x0, float y0, float x1, float y1, float t, uint32_t c) {
        const float ax = x0 * S, ay = y0 * S, bx = x1 * S, by = y1 * S, R = t * S / 2;
        const float dx = bx - ax, dy = by - ay, len2 = std::max(1e-4f, dx * dx + dy * dy);
        for (int y = (int)(std::min(ay, by) - R - 1); y <= (int)(std::max(ay, by) + R + 1); y++)
            for (int x = (int)(std::min(ax, bx) - R - 1); x <= (int)(std::max(ax, bx) + R + 1); x++) {
                const float px = x + 0.5f - ax, py = y + 0.5f - ay;
                const float k = std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f);
                const float ex = px - k * dx, ey = py - k * dy;
                const float cov = std::clamp(R - std::sqrt(ex * ex + ey * ey) + 0.5f, 0.0f, 1.0f);
                if (cov > 0) blendP(x, y, c, (int)(cov * 255));
            }
    }

    /// Image drawn inside a circle of radius r (cut to the circle, soft edge)
    void imageRound(const Image& im, float cx, float cy, float r) {
        if (!im.ok()) return;
        const float s = std::min(2 * r / im.w, 2 * r / im.h);
        const float X = cx * S, Y = cy * S, R = r * S;
        drawImage(im, X - im.w * s * S / 2, Y - im.h * s * S / 2, im.w * s * S, im.h * s * S, X, Y, R);
    }

    /// Clip in layout units
    void setClip(float x, float y, float w, float h) {
        m_cx0 = std::max(0, (int)(x * S)); m_cy0 = std::max(0, (int)(y * S));
        m_cx1 = std::min(PW, (int)((x + w) * S)); m_cy1 = std::min(PH, (int)((y + h) * S));
    }
    void resetClip() { m_cx0 = 0; m_cy0 = 0; m_cx1 = PW; m_cy1 = PH; }

    /// One pixel of the back buffer (pixel units)
    void blendP(int x, int y, uint32_t c, int alpha) {
        if (x < m_cx0 || y < m_cy0 || x >= m_cx1 || y >= m_cy1 || alpha <= 0) return;
        uint32_t& d = m_buf[y * PW + x];
        const int a = alpha * (int)(c >> 24) / 255;
        if (a >= 255) { d = c | 0xff000000; return; }
        const int r = ((c & 0xff) * a + (d & 0xff) * (255 - a)) / 255;
        const int g = (((c >> 8) & 0xff) * a + ((d >> 8) & 0xff) * (255 - a)) / 255;
        const int b = (((c >> 16) & 0xff) * a + ((d >> 16) & 0xff) * (255 - a)) / 255;
        d = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xff000000;
    }

    /// Filled rectangle with rounded corners (radius r), antialiased edges (layout units)
    void rect(float x, float y, float w, float h, uint32_t c, float r = 0) {
        const float X0 = x * S, Y0 = y * S, X1 = (x + w) * S, Y1 = (y + h) * S, R = std::min(r * S, std::min(X1 - X0, Y1 - Y0) / 2);
        const int ix0 = std::max(m_cx0, (int)std::floor(X0)), ix1 = std::min(m_cx1, (int)std::ceil(X1));
        const int iy0 = std::max(m_cy0, (int)std::floor(Y0)), iy1 = std::min(m_cy1, (int)std::ceil(Y1));
        // inside the edges and away from the corners every pixel is fully covered: plain fill
        const int fx0 = std::max(ix0, (int)std::ceil(X0 + R + 0.5f)), fx1 = std::min(ix1, (int)std::floor(X1 - R - 0.5f));
        for (int py = iy0; py < iy1; py++) {
            const float fy = py + 0.5f;
            const float covY = std::clamp(std::min(fy - Y0, Y1 - fy) + 0.5f, 0.0f, 1.0f);
            const bool band = covY >= 1.0f && fy >= Y0 + R && fy <= Y1 - R;   // a row without corners
            if (band && fx1 > fx0) {
                fillSpan(py, ix0, fx0, X0, X1, c);
                fillRow(py, fx0, fx1, c);
                fillSpan(py, fx1, ix1, X0, X1, c);
                continue;
            }
            for (int px = ix0; px < ix1; px++) {
                const float fx = px + 0.5f;
                float cov = std::min(covY, std::clamp(std::min(fx - X0, X1 - fx) + 0.5f, 0.0f, 1.0f));
                if (R > 0) {
                    const float dx = fx < X0 + R ? X0 + R - fx : (fx > X1 - R ? fx - (X1 - R) : 0);
                    const float dy = fy < Y0 + R ? Y0 + R - fy : (fy > Y1 - R ? fy - (Y1 - R) : 0);
                    if (dx > 0 && dy > 0) cov = std::min(cov, std::clamp(R - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f));
                }
                if (cov > 0) blendP(px, py, c, (int)(cov * 255));
            }
        }
    }

    /// Pixels [a, b) of row y fully covered by colour c (already clipped)
    void fillRow(int y, int a, int b, uint32_t c) {
        uint32_t* d = &m_buf[y * PW];
        const int al = (int)(c >> 24);
        if (al >= 255) {
            std::fill(d + a, d + b, c | 0xff000000);
            return;
        }
        if (al <= 0) return;
        const int r = (c & 0xff) * al, g = ((c >> 8) & 0xff) * al, bl = ((c >> 16) & 0xff) * al, ia = 255 - al;
        for (int x = a; x < b; x++) {
            const uint32_t o = d[x];
            d[x] = (uint32_t)((r + (o & 0xff) * ia) / 255) | ((uint32_t)((g + ((o >> 8) & 0xff) * ia) / 255) << 8) |
                   ((uint32_t)((bl + ((o >> 16) & 0xff) * ia) / 255) << 16) | 0xff000000;
        }
    }

    /// The left or right edge pixels [a, b) of a corner-free row: horizontal coverage only
    void fillSpan(int y, int a, int b, float X0, float X1, uint32_t c) {
        for (int x = a; x < b; x++) {
            const float fx = x + 0.5f;
            const float cov = std::clamp(std::min(fx - X0, X1 - fx) + 0.5f, 0.0f, 1.0f);
            if (cov > 0) blendP(x, y, c, (int)(cov * 255));
        }
    }

    /// Rounded outline of thickness t
    void frame(float x, float y, float w, float h, uint32_t c, float t, float r) {
        rect(x, y, w, t, c);
        rect(x, y + h - t, w, t, c);
        rect(x, y + t, t, h - 2 * t, c);
        rect(x + w - t, y + t, t, h - 2 * t, c);
        (void)r;
    }

    /// Image scaled to fit (w x h), centered, keeping its aspect ratio (layout units)
    void image(const Image& im, float x, float y, float w, float h) {
        if (!im.ok()) return;
        const float s = std::min(w / im.w, h / im.h);
        const float dw = im.w * s, dh = im.h * s;
        drawImage(im, (x + (w - dw) / 2) * S, (y + (h - dh) / 2) * S, dw * S, dh * S);
    }

    /// Bilinear sample (premultiplied, so no dark fringes); u, v in source pixels
    static void sample(const Image& im, float u, float v, float& r, float& g, float& b, float& a) {
        const float sx = u - 0.5f, sy = v - 0.5f;
        const int ix = (int)std::floor(sx), iy = (int)std::floor(sy);
        const float tx = sx - ix, ty = sy - iy;
        r = g = b = a = 0;
        for (int q = 0; q < 4; q++) {
            const int xx = std::clamp(ix + (q & 1), 0, im.w - 1), yy = std::clamp(iy + (q >> 1), 0, im.h - 1);
            const float wgt = ((q & 1) ? tx : 1 - tx) * ((q >> 1) ? ty : 1 - ty);
            const uint32_t p = im.px[yy * im.w + xx];
            const float pa = (p >> 24) / 255.0f * wgt;
            r += (p & 0xff) * pa, g += ((p >> 8) & 0xff) * pa, b += ((p >> 16) & 0xff) * pa, a += pa;
        }
        if (a > 0.001f) r /= a, g /= a, b /= a;
    }

    /// Image into a pixel rectangle. Without a round cut it is filtered once per size (kept in the
    /// Image) and then only copied; position snapped to whole pixels.
    void drawImage(const Image& im, float X, float Y, float DW, float DH, float ccx = 0, float ccy = 0, float cr = 0) {
        if (cr > 0) {
            filterImage(im, X, Y, DW, DH, ccx, ccy, cr);
            return;
        }
        const int x0 = (int)std::lround(X), y0 = (int)std::lround(Y);
        const int cw = std::max(1, (int)std::lround(X + DW) - x0), ch = std::max(1, (int)std::lround(Y + DH) - y0);
        if (im.cw != cw || im.ch != ch || im.csrc != im.px.data() || im.cpx.size() != (size_t)cw * ch) {
            im.cpx.assign((size_t)cw * ch, 0);
            filterInto(im, (float)cw, (float)ch, im.cpx.data(), cw, ch);
            im.cw = cw, im.ch = ch, im.csrc = im.px.data();
        }
        const int ax = std::max(m_cx0, x0), bx = std::min(m_cx1, x0 + cw);
        const int ay = std::max(m_cy0, y0), by = std::min(m_cy1, y0 + ch);
        for (int y = ay; y < by; y++) {
            const uint32_t* src = &im.cpx[(size_t)(y - y0) * cw];
            for (int x = ax; x < bx; x++) {
                const uint32_t p = src[x - x0];
                if (p >> 24) blendP(x, y, p | 0xff000000, (int)(p >> 24));
            }
        }
    }

    /// Filters the image to dw x dh pixels into out (RGBA, straight alpha)
    static void filterInto(const Image& im, float DW, float DH, uint32_t* out, int ow, int oh) {
        const float kx = im.w / DW, ky = im.h / DH;
        const int n = std::clamp((int)std::ceil(std::max(kx, ky)), 1, 3);
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++) {
                float R = 0, G = 0, B = 0, A = 0;
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++) {
                        const float fx = x + (i + 0.5f) / n, fy = y + (j + 0.5f) / n;
                        if (fx >= DW || fy >= DH) continue;
                        float r, g, b, a;
                        sample(im, fx * kx, fy * ky, r, g, b, a);
                        R += r * a, G += g * a, B += b * a, A += a;
                    }
                if (A <= 0.001f) continue;
                const int al = std::min(255, (int)(A / (n * n) * 255));
                out[y * ow + x] = rgba((uint8_t)std::min(255.0f, R / A), (uint8_t)std::min(255.0f, G / A), (uint8_t)std::min(255.0f, B / A), (uint8_t)al);
            }
    }

    /// Image into a pixel rectangle, filtered per pixel (the round cut); a box of samples when shrinking a lot
    void filterImage(const Image& im, float X, float Y, float DW, float DH, float ccx, float ccy, float cr) {
        const float kx = im.w / DW, ky = im.h / DH;
        const int n = std::clamp((int)std::ceil(std::max(kx, ky)), 1, 3);   // samples per axis
        const int x0 = std::max(m_cx0, (int)std::floor(X)), x1 = std::min(m_cx1, (int)std::ceil(X + DW));
        const int y0 = std::max(m_cy0, (int)std::floor(Y)), y1 = std::min(m_cy1, (int)std::ceil(Y + DH));
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                float edge = 1;
                if (cr > 0) {
                    const float d = std::sqrt((x + 0.5f - ccx) * (x + 0.5f - ccx) + (y + 0.5f - ccy) * (y + 0.5f - ccy));
                    edge = std::clamp(cr - d + 0.5f, 0.0f, 1.0f);
                    if (edge <= 0) continue;
                }
                float R = 0, G = 0, B = 0, A = 0;
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++) {
                        const float fx = x + (i + 0.5f) / n, fy = y + (j + 0.5f) / n;
                        if (fx < X || fy < Y || fx >= X + DW || fy >= Y + DH) continue;
                        float r, g, b, a;
                        sample(im, (fx - X) * kx, (fy - Y) * ky, r, g, b, a);
                        R += r * a, G += g * a, B += b * a, A += a;
                    }
                if (A <= 0.001f) continue;
                const uint32_t c = rgba((uint8_t)std::min(255.0f, R / A), (uint8_t)std::min(255.0f, G / A), (uint8_t)std::min(255.0f, B / A));
                blendP(x, y, c, (int)(A / (n * n) * 255 * edge));
            }
    }

    /// Width of a UTF-8 string at size px (layout units)
    int textWidth(const std::string& s, int px) {
        int w = 0;
        const int P = (int)std::lround(px * S);
        for (uint32_t cp : decode(s)) w += glyph(cp, P).adv;
        return (int)std::lround(w / S);
    }

    /// Draws UTF-8 text with its top at y; clipped to maxW with "..." when given (layout units)
    int text(const std::string& s, float x, float y, int px, uint32_t c, int maxW = 0) {
        const int P = (int)std::lround(px * S);
        std::vector<uint32_t> cps = decode(s);
        if (maxW > 0 && textWidth(s, px) > maxW) {
            const float M = maxW * S;
            const int dots = glyph('.', P).adv * 3;
            int w = 0;
            size_t n = 0;
            while (n < cps.size() && w + glyph(cps[n], P).adv + dots <= M) w += glyph(cps[n++], P).adv;
            cps.resize(n);
            cps.push_back('.'); cps.push_back('.'); cps.push_back('.');
        }
        const int base = (int)std::lround(y * S) + P * 4 / 5;
        const int x0 = (int)std::lround(x * S);
        int pen = x0;
        for (uint32_t cp : cps) {
            const Glyph& g = glyph(cp, P);
            for (int j = 0; j < g.h; j++)
                for (int i = 0; i < g.w; i++)
                    if (g.bmp[j * g.w + i]) blendP(pen + g.left + i, base - g.top + j, c, g.bmp[j * g.w + i]);
            pen += g.adv;
        }
        return (int)std::lround((pen - x0) / S);
    }

    void textCentered(const std::string& s, float cx, float y, int px, uint32_t c, int maxW = 0) {
        const int w = std::min(maxW > 0 ? maxW : 100000, textWidth(s, px));
        text(s, cx - w / 2, y, px, c, maxW);
    }

private:
    void drawFps() {
        const u64 now = armGetSystemTick();
        const double draw = m_fpsLast && g_frameStart ? armTicksToNs(now - g_frameStart) / 1e6 : 0;
        if (m_fpsLast) {
            const double ft = armTicksToNs(now - m_fpsLast) / 1e6;
            m_fpsFrames++;
            m_fpsSum += ft;
            m_fpsDraw += draw;
            if (ft > m_fpsWorst) m_fpsWorst = ft;
        }
        m_fpsLast = now;
        if (m_fpsSum >= 500) {   // two updates a second
            std::snprintf(m_fpsText, sizeof(m_fpsText), "%.0f FPS   %.1f ms (max %.0f)   draw %.1f ms",
                          1000.0 * m_fpsFrames / m_fpsSum, m_fpsSum / m_fpsFrames, m_fpsWorst, m_fpsDraw / m_fpsFrames);
            m_fpsSlow = m_fpsWorst > 25;
            m_fpsFrames = 0;
            m_fpsSum = m_fpsDraw = m_fpsWorst = 0;
        }
        if (!m_fpsText[0]) return;
        const int w = textWidth(m_fpsText, 15) + 20;
        rect(W - w - 8, 4, w, 26, rgba(0, 0, 0, 190), 8);
        text(m_fpsText, W - w + 2, 9, 15, m_fpsSlow ? rgba(255, 196, 0) : rgba(120, 230, 120));
    }
    u64 m_fpsLast = 0;
    int m_fpsFrames = 0;
    double m_fpsSum = 0, m_fpsDraw = 0, m_fpsWorst = 0;
    bool m_fpsSlow = false;
    char m_fpsText[96] = {};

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
    int m_cx0 = 0, m_cy0 = 0, m_cx1 = PW, m_cy1 = PH;
    std::map<uint64_t, Glyph> m_glyphs;
};

}  // namespace gfx
