// "Vitrine" (showcase): one amiibo of the collection in full screen, on a lit pedestal. The figure's
// picture is a card in 3D (real perspective, drawn on the CPU): turn it with the right stick or by
// tilting the controller (motion sensor), zoom with ZL/ZR, move it with the left stick, flip it with X
// to its back with the figure's details. There are no 3D models of amiibo: the picture is the front.
#pragma once
#include "tab_collection.hpp"

namespace app::showcase {

constexpr float kPi = 3.14159265f;
constexpr int kBaseX = gfx::W / 2, kBaseY = 560;   // where the figure stands on the pedestal
constexpr float kCam = 1300.0f;                    // camera distance (perspective strength)

inline bool g_open = false;
inline int g_idx = 0;                              // index into collection::g_view
inline std::vector<uint32_t> g_bg;
inline gfx::Image g_back;                          // the back of the card (details)
inline gfx::Image g_big;                           // the picture, doubled with a sharp filter
inline u64 g_bigId = ~0ull;
inline const gfx::Image* g_bigSrc = nullptr;

/// The pictures are small (~300 px); doubled once with Catmull-Rom they stay crisp when large
inline const gfx::Image* sharpPicture(u64 id, const gfx::Image* im) {
    if (!im || !im->ok()) return im;
    if (g_bigId == id && g_bigSrc == im && g_big.ok()) return &g_big;
    const int f = im->h < 500 ? 2 : 1;
    if (f == 1) return im;
    g_big.w = im->w * f, g_big.h = im->h * f;
    g_big.px.assign(g_big.w * g_big.h, 0);
    stbir_resize_uint8_generic((const unsigned char*)im->px.data(), im->w, im->h, im->w * 4, (unsigned char*)g_big.px.data(), g_big.w,
                               g_big.h, g_big.w * 4, 4, 3, 0, STBIR_EDGE_CLAMP, STBIR_FILTER_CATMULLROM, STBIR_COLORSPACE_SRGB, nullptr);
    g_bigId = id, g_bigSrc = im;
    return &g_big;
}
inline uint32_t g_acc = 0;
inline float g_yaw = 0, g_pitch = 0, g_yawT = 0, g_pitchT = 0, g_zoom = 1, g_zoomT = 1, g_panX = 0, g_panY = 0;
inline float g_gyroYaw = 0, g_gyroPitch = 0;
inline bool g_gyro = true, g_gyroOk = false, g_gyroBase = false;
inline float g_baseX = 0, g_baseY = 0;
inline u64 g_lastInput = 0;
inline HidSixAxisSensorHandle g_six[4]{};

struct Mote {
    float x, y, v, r, a;
};
inline std::vector<Mote> g_motes;


// ---------------------------------------------------------------- colours

inline uint32_t hsv(float h, float s, float v) {
    h = std::fmod(h, 1.0f) * 6;
    const int i = (int)h;
    const float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float r, g, b;
    switch (i) {
        case 0: r = v, g = t, b = p; break;
        case 1: r = q, g = v, b = p; break;
        case 2: r = p, g = v, b = t; break;
        case 3: r = p, g = q, b = v; break;
        case 4: r = t, g = p, b = v; break;
        default: r = v, g = p, b = q; break;
    }
    return rgba((u8)(r * 255), (u8)(g * 255), (u8)(b * 255));
}

/// Every series its own colour (stays the same between visits)
inline uint32_t seriesColour(u8 series) { return hsv(std::fmod(series * 0.137f + 0.55f, 1.0f), 0.62f, 0.95f); }

inline uint8_t ch(uint32_t c, int s) { return (c >> s) & 0xff; }

// ---------------------------------------------------------------- shapes

/// Soft filled ellipse (layout units in, drawn in pixels): full colour inside, fading out over "soft" pixels
inline void ellipse(float lcx, float lcy, float lrx, float lry, uint32_t c, float soft = 1.5f, int alphaMax = 255) {
    const float cx = lcx * gfx::S, cy = lcy * gfx::S, rx = lrx * gfx::S, ry = lry * gfx::S;
    const int x0 = (int)(cx - rx - soft), x1 = (int)(cx + rx + soft), y0 = (int)(cy - ry - soft), y1 = (int)(cy + ry + soft);
    const float irx = 1.0f / rx, iry = 1.0f / ry, m = std::min(rx, ry);
    gfx::g_rows.run(std::max(0, y0), std::min(gfx::PH - 1, y1), [&](int ya, int yb) {
        for (int y = ya; y <= yb; y++) {
            const float dy = (y + 0.5f - cy) * iry;
            for (int x = x0; x <= x1; x++) {
                const float dx = (x + 0.5f - cx) * irx;
                const float d = (std::sqrt(dx * dx + dy * dy) - 1.0f) * m;   // ~pixels outside the edge
                if (d >= soft) continue;
                const float a = d <= -soft ? 1.0f : 0.5f - d / (2 * soft);
                g_r.blendP(x, y, c, (int)(a * alphaMax));
            }
        }
    });
}

/// Radial glow: alpha falls off with the square of the distance (layout units in)
inline void glow(float lcx, float lcy, float lrx, float lry, uint32_t c, int alphaMax) {
    const float cx = lcx * gfx::S, cy = lcy * gfx::S, rx = lrx * gfx::S, ry = lry * gfx::S;
    if (alphaMax <= 0 || rx < 0.5f || ry < 0.5f) return;
    const float irx = 1.0f / rx, iry = 1.0f / ry;
    const auto rows = [&](int ya, int yb) {
        for (int y = ya; y <= yb; y++) {
            const float dy = (y - cy) * iry, dy2 = dy * dy;
            if (dy2 >= 1) continue;
            // only the span of x inside the ellipse on this row
            const float half = rx * std::sqrt(1 - dy2);
            for (int x = (int)(cx - half); x <= (int)(cx + half); x++) {
                const float dx = (x - cx) * irx, d = dx * dx + dy2;
                if (d >= 1) continue;
                g_r.blendP(x, y, c, (int)((1 - d) * (1 - d) * alphaMax));
            }
        }
    };
    const int y0 = std::max(0, (int)(cy - ry)), y1 = std::min(gfx::PH - 1, (int)(cy + ry));
    if (rx * ry < 2000) rows(y0, y1);   // small (motes): not worth the threads
    else gfx::g_rows.run(y0, y1, rows);
}

// ---------------------------------------------------------------- the card in 3D

/// Draws the picture as a flat card standing at (px, py) (the middle of its lower edge), w x h pixels,
/// turned by yaw (around the vertical axis) and pitch (tipped back / forward), in perspective.
/// The back (|yaw| > 90 degrees) shows "back" mirrored the right way round. Light and a glare follow the turn.
inline void card3d(const gfx::Image& front, const gfx::Image* back, float lpx, float lpy, float lw, float lh, float yaw, float pitch) {
    const float px = lpx * gfx::S, py = lpy * gfx::S, w = lw * gfx::S, h = lh * gfx::S;
    const float ca = std::cos(yaw), sa = std::sin(yaw), cb = std::cos(pitch), sb = std::sin(pitch);
    const bool showBack = ca < 0;
    const gfx::Image& im = showBack && back && back->ok() ? *back : front;
    if (!im.ok()) return;
    // plane point (u, v) with u in [-w/2, w/2], v in [-h, 0] (up is negative) -> R = Ry(yaw) * Rx(pitch)
    const float c0x = ca, c0y = 0, c0z = -sa;
    const float c1x = sa * sb, c1y = cb, c1z = ca * sb;
    const float D = kCam * gfx::S;
    const float H[3][3] = {{D * c0x + px * c0z, D * c1x + px * c1z, px * D},
                           {D * c0y + py * c0z, D * c1y + py * c1z, py * D},
                           {c0z, c1z, D}};
    // the corners on the screen
    float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
    for (float u : {-w / 2, w / 2})
        for (float v : {-h, 0.0f}) {
            const float W = H[2][0] * u + H[2][1] * v + H[2][2];
            if (W <= 1) return;   // behind the camera
            const float sx = (H[0][0] * u + H[0][1] * v + H[0][2]) / W, sy = (H[1][0] * u + H[1][1] * v + H[1][2]) / W;
            bx0 = std::min(bx0, sx), bx1 = std::max(bx1, sx), by0 = std::min(by0, sy), by1 = std::max(by1, sy);
        }
    // inverse (adjugate / determinant)
    const float a = H[0][0], b = H[0][1], c = H[0][2], d = H[1][0], e = H[1][1], f = H[1][2], g = H[2][0], hh = H[2][1], k = H[2][2];
    const float det = a * (e * k - f * hh) - b * (d * k - f * g) + c * (d * hh - e * g);
    if (std::fabs(det) < 1e-6f) return;
    const float I[3][3] = {{(e * k - f * hh) / det, (c * hh - b * k) / det, (b * f - c * e) / det},
                           {(f * g - d * k) / det, (a * k - c * g) / det, (c * d - a * f) / det},
                           {(d * hh - e * g) / det, (b * g - a * hh) / det, (a * e - b * d) / det}};
    const int X0 = std::max(0, (int)bx0 - 1), X1 = std::min(gfx::PW - 1, (int)bx1 + 1);
    const int Y0 = std::max(0, (int)by0 - 1), Y1 = std::min(gfx::PH - 1, (int)by1 + 1);
    // light: brighter when facing the camera; glare band moves with the turn
    const float facing = std::fabs(ca) * cb;
    const float shade = 0.72f + 0.28f * facing;
    const float glarePos = std::sin(yaw) * 0.9f + sb * 0.7f;
    uint32_t* buf = g_r.buffer().data();
    // glare = exp(-gd^2 * 18) * 90 * facing, from a table over gd in [-2, 2] (exp per pixel was a big part of the frame)
    static float glareTab[513];
    static float glareFacing = -1;
    if (glareFacing != facing) {
        for (int i = 0; i <= 512; i++) {
            const float gd = (i - 256) / 128.0f;
            glareTab[i] = std::exp(-gd * gd * 18.0f) * 90.0f * facing;
        }
        glareFacing = facing;
    }
    const float iw = 1.0f / w, ih = 1.0f / h;
    gfx::g_rows.run(Y0, Y1, [&](int ya, int yb) {
    for (int y = ya; y <= yb; y++) {
        float U = I[0][0] * X0 + I[0][1] * y + I[0][2];
        float V = I[1][0] * X0 + I[1][1] * y + I[1][2];
        float Wd = I[2][0] * X0 + I[2][1] * y + I[2][2];
        for (int x = X0; x <= X1; x++, U += I[0][0], V += I[1][0], Wd += I[2][0]) {
            if (Wd == 0) continue;
            const float rw = 1.0f / Wd;
            const float u = U * rw, v = V * rw;
            // soft edge of the card (about one pixel): no stair steps when it is turned
            const float edge = std::min(std::min(u + w / 2, w / 2 - u), std::min(v + h, -v));
            if (edge <= -0.5f) continue;
            const float edgeCov = std::min(1.0f, edge + 0.5f);
            float fu = (u + w / 2) * iw;
            if (showBack) fu = 1 - fu;   // the back reads the right way round
            const float fv = (v + h) * ih;
            float r, gg, bl, al;
            gfx::Renderer::sample(im, std::clamp(fu, 0.0f, 1.0f) * im.w, std::clamp(fv, 0.0f, 1.0f) * im.h, r, gg, bl, al);
            al *= edgeCov;
            if (al < 0.01f) continue;
            // glare: a soft diagonal band
            const float gd = (fu - 0.5f) * 0.8f + (fv - 0.5f) * 0.6f - glarePos;
            const int gi = (int)(gd * 128.0f + 256.5f);
            const float gl = gi < 0 || gi > 512 ? 0.0f : glareTab[gi];
            r = std::min(255.0f, r * shade + gl), gg = std::min(255.0f, gg * shade + gl), bl = std::min(255.0f, bl * shade + gl);
            const int A = (int)(al * 255);
            uint32_t& dst = buf[y * gfx::PW + x];
            const int dr = dst & 0xff, dg = (dst >> 8) & 0xff, db = (dst >> 16) & 0xff;
            dst = (uint32_t)((int)r * A / 255 + dr * (255 - A) / 255) | ((uint32_t)((int)gg * A / 255 + dg * (255 - A) / 255) << 8) |
                  ((uint32_t)((int)bl * A / 255 + db * (255 - A) / 255) << 16) | 0xff000000u;
        }
    }
    });
}

// ---------------------------------------------------------------- set-up

inline const Owned* current() {
    if (collection::g_view.empty()) return nullptr;
    g_idx = std::clamp(g_idx, 0, (int)collection::g_view.size() - 1);
    return &g_owned[collection::g_view[g_idx]];
}

/// Background: dark room, a spotlight from above, the series' colour in the air
inline void makeRoom() {
    g_bg.assign(gfx::PW * gfx::PH, 0);
    const float ar = ch(g_acc, 0), ag = ch(g_acc, 8), ab = ch(g_acc, 16);
    for (int y = 0; y < gfx::PH; y++)
        for (int x = 0; x < gfx::PW; x++) {
            const float nx = (x - gfx::PW / 2.0f) / (gfx::PW / 2.0f), ny = (float)y / gfx::PH;
            const float vign = std::max(0.0f, 1 - (nx * nx * 0.55f + (ny - 0.55f) * (ny - 0.55f) * 1.4f));
            // cone: widens downwards
            const float cw = 0.12f + ny * 0.42f;
            const float cone = std::max(0.0f, 1 - std::fabs(nx) / cw) * (1 - ny * 0.35f);
            const float l = 10 + 22 * vign + 46 * cone * cone;
            const float t = 0.10f + 0.12f * vign;
            g_bg[y * gfx::PW + x] = rgba((u8)std::min(255.0f, l * (1 - t) + ar * t * vign * 0.6f), (u8)std::min(255.0f, l * (1 - t) + ag * t * vign * 0.6f),
                                        (u8)std::min(255.0f, (l + 6) * (1 - t) + ab * t * vign * 0.6f));
        }
}

/// The back of the card: rendered once into the screen buffer, then copied out
inline void makeBack(const Owned& o) {
    constexpr int BW = 360, BH = 440;
    constexpr uint32_t kKey = 0xff030201;   // never drawn otherwise: marks "outside the card"
    std::vector<uint32_t> save = g_r.buffer();
    g_r.rect(0, 0, BW, BH, kKey);
    g_r.rect(0, 0, BW, BH, rgba(28, 30, 40), 26);
    g_r.rect(0, 0, BW, 92, mix(rgba(28, 30, 40), g_acc, 0.55f), 26);
    g_r.rect(0, 60, BW, 32, mix(rgba(28, 30, 40), g_acc, 0.55f));
    g_r.textCentered(o.name, BW / 2, 18, 24, rgba(255, 255, 255), BW - 30);
    g_r.textCentered(seriesName(seriesOf(o.id)), BW / 2, 54, 15, rgba(255, 255, 255, 210), BW - 30);
    int ty = 116;
    auto row = [&](const char* k, const std::string& v) {
        g_r.text(k, 22, ty, 15, cDim);
        g_r.text(v, 140, ty, 15, cText, BW - 160);
        ty += 30;
    };
    const char* fig = dbName(o.id);
    static const char* kTypeDe[] = {"Figur", "Karte", "Wolle", "Band"};
    static const char* kTypeEn[] = {"Figure", "Card", "Yarn", "Band"};
    const int type = (int)((o.id >> 32) & 0xff);
    row(L("Figur", "Figure"), fig ? fig : L("unbekannt", "unknown"));
    row(L("Art", "Type"), type < 4 ? (g_de ? kTypeDe[type] : kTypeEn[type]) : "?");
    row("ID", idString(o.id));
    row("UID", o.uid.empty() ? "-" : o.uid);
    row(L("Spielstand", "Save data"), o.area ? L("vorhanden", "yes") : L("keiner", "none"));
    row(L("Besitzer-Mii", "Owner Mii"), o.mii ? L("ja", "yes") : L("nein", "no"));
    row(L("Ordner", "Folder"), o.group.empty() ? L("Eigene", "Own") : o.group);
    g_r.textCentered("NX2 Amiibo", BW / 2, BH - 40, 14, cFaint);
    const int PBW = (int)(BW * gfx::S), PBH = (int)(BH * gfx::S);
    g_back.w = PBW, g_back.h = PBH;
    g_back.px.resize(PBW * PBH);
    for (int y = 0; y < PBH; y++)
        for (int x = 0; x < PBW; x++) {
            const uint32_t p = g_r.buffer()[y * gfx::PW + x];
            g_back.px[y * PBW + x] = p == kKey ? 0 : p;
        }
    // the corners: coverage from the shape itself (the key colour would leave a fringe)
    const float R = 26 * gfx::S;
    for (int y = 0; y < PBH; y++)
        for (int x = 0; x < PBW; x++) {
            const float fx = x + 0.5f, fy = y + 0.5f;
            const float dx = fx < R ? R - fx : (fx > PBW - R ? fx - (PBW - R) : 0);
            const float dy = fy < R ? R - fy : (fy > PBH - R ? fy - (PBH - R) : 0);
            if (dx <= 0 || dy <= 0) continue;
            const float cov = std::clamp(R - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
            const uint32_t base = y < 92 * gfx::S ? mix(rgba(28, 30, 40), g_acc, 0.55f) : rgba(28, 30, 40);
            g_back.px[y * PBW + x] = cov <= 0 ? 0 : ((base & 0xffffff) | ((uint32_t)(cov * 255) << 24));
        }
    g_r.buffer() = std::move(save);
}

inline void setFigure(int idx, float spinIn) {
    g_idx = idx;
    const Owned* o = current();
    if (!o) return;
    g_acc = seriesColour(seriesOf(o->id));
    makeRoom();
    makeBack(*o);
    g_motes.clear();
    for (int i = 0; i < 26; i++)
        g_motes.push_back({(float)(kBaseX - 300 + randomGet64() % 600), (float)(200 + randomGet64() % 400), 0.2f + (randomGet64() % 100) / 160.0f,
                           1.5f + (randomGet64() % 100) / 40.0f, 0.3f + (randomGet64() % 100) / 140.0f});
    // turn in from the side
    g_yawT = std::round(g_yawT / (2 * kPi)) * 2 * kPi;
    g_yaw = g_yawT + spinIn;
}

inline void startGyro() {
    hidGetSixAxisSensorHandles(&g_six[0], 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    hidGetSixAxisSensorHandles(&g_six[1], 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
    hidGetSixAxisSensorHandles(&g_six[2], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
    g_gyroOk = false;
    for (auto& h : g_six) g_gyroOk |= R_SUCCEEDED(hidStartSixAxisSensor(h));
    g_gyroBase = false;
}

inline void stopGyro() {
    for (auto& h : g_six) hidStopSixAxisSensor(h);
}

inline void open(int idx) {
    g_open = true;
    g_yawT = g_pitchT = g_pitch = 0;
    g_zoom = 0.6f, g_zoomT = 1, g_panX = g_panY = 0;
    g_gyroYaw = g_gyroPitch = 0;
    setFigure(idx, -kPi * 0.9f);
    startGyro();
    g_lastInput = nowMs();
}

inline void close() {
    g_open = false;
    stopGyro();
    g_bg.clear();
    g_bg.shrink_to_fit();
    collection::g_cur = std::clamp(g_idx, 0, std::max(0, (int)collection::g_view.size() - 1));
    collection::g_first = std::min(collection::g_first, collection::g_cur / collection::kCols);
    if (collection::g_cur / collection::kCols >= collection::g_first + collection::kRows)
        collection::g_first = collection::g_cur / collection::kCols - collection::kRows + 1;
}

// ---------------------------------------------------------------- input

/// Gravity direction of the controller in hand: tilt it to turn the card
inline void readGyro() {
    if (!g_gyro || !g_gyroOk) {
        g_gyroYaw *= 0.9f, g_gyroPitch *= 0.9f;
        return;
    }
    const u32 style = padGetStyleSet(&g_pad);
    HidSixAxisSensorHandle h = (style & HidNpadStyleTag_NpadHandheld) ? g_six[0] : (style & HidNpadStyleTag_NpadFullKey) ? g_six[1] : g_six[3];
    HidSixAxisSensorState st{};
    if (!hidGetSixAxisSensorStates(h, &st, 1)) return;
    const float ax = st.acceleration.x, ay = st.acceleration.y;
    if (std::fabs(ax) + std::fabs(ay) + std::fabs(st.acceleration.z) < 0.3f) return;   // no data
    if (!g_gyroBase) {
        g_baseX = ax, g_baseY = ay;
        g_gyroBase = true;
    }
    const float tY = std::clamp((ax - g_baseX) * 1.6f, -0.9f, 0.9f);
    const float tP = std::clamp((ay - g_baseY) * 1.2f, -0.5f, 0.5f);
    g_gyroYaw += (tY - g_gyroYaw) * 0.2f;
    g_gyroPitch += (tP - g_gyroPitch) * 0.2f;
}

inline void input(u64 down, u64 held) {
    const HidAnalogStickState rs = padGetStickPos(&g_pad, 1), ls = padGetStickPos(&g_pad, 0);
    const float rx = rs.x / 32767.0f, ry = rs.y / 32767.0f, lx = ls.x / 32767.0f, ly = ls.y / 32767.0f;
    const u64 now = nowMs();
    if (down || std::fabs(rx) > 0.15f || std::fabs(ry) > 0.15f || std::fabs(lx) > 0.15f || std::fabs(ly) > 0.15f) g_lastInput = now;
    if (down & HidNpadButton_B) {
        close();
        return;
    }
    // turn: the right stick spins freely (all the way round to the back), and tips it back / forward
    if (std::fabs(rx) > 0.15f) g_yawT += rx * 0.075f;
    g_pitchT = std::fabs(ry) > 0.15f ? -ry * 0.45f : 0.0f;
    if (std::fabs(lx) > 0.15f) g_panX = std::clamp(g_panX + lx * 9, -380.0f, 380.0f);
    if (std::fabs(ly) > 0.15f) g_panY = std::clamp(g_panY - ly * 7, -160.0f, 220.0f);
    if (held & HidNpadButton_ZR) g_zoomT = std::min(1.9f, g_zoomT * 1.025f);
    if (held & HidNpadButton_ZL) g_zoomT = std::max(0.55f, g_zoomT / 1.025f);
    if (down & HidNpadButton_X) g_yawT = (std::cos(g_yawT) >= 0 ? std::round(g_yawT / (2 * kPi)) * 2 * kPi + kPi : std::round((g_yawT - kPi) / (2 * kPi)) * 2 * kPi + 2 * kPi);
    if (down & HidNpadButton_Y) {
        g_yawT = std::round(g_yawT / (2 * kPi)) * 2 * kPi;
        g_zoomT = 1, g_panX = g_panY = 0;
        g_gyroBase = false;
    }
    if (down & HidNpadButton_Minus) {
        g_gyro = !g_gyro;
        g_gyroBase = false;
        toast(g_gyro ? L("Bewegungssteuerung an", "Motion control on") : L("Bewegungssteuerung aus", "Motion control off"));
    }
    const int n = (int)collection::g_view.size();
    if (n > 1 && (down & (HidNpadButton_Left | HidNpadButton_Right))) {
        const bool next = down & HidNpadButton_Right;
        setFigure((g_idx + (next ? 1 : n - 1)) % n, next ? -kPi * 0.9f : kPi * 0.9f);
    }
    readGyro();
}

// ---------------------------------------------------------------- drawing

inline void draw() {
    const Owned* o = current();
    if (!o) {
        close();
        return;
    }
    const u64 now = nowMs();
    // idle: a slow sway so it looks alive
    const bool idle = now - g_lastInput > 4000 && std::fabs(g_gyroYaw) < 0.05f;
    const float sway = idle ? std::sin((now % 100000) / 1600.0f) * 0.28f : 0.0f;
    g_yaw += (g_yawT + sway - g_yaw) * 0.14f;
    g_pitch += (g_pitchT - g_pitch) * 0.14f;
    g_zoom += (g_zoomT - g_zoom) * 0.16f;
    const float yaw = g_yaw + g_gyroYaw, pitch = g_pitch + g_gyroPitch + 0.06f;

    g_r.blit(g_bg);
    const float bx = kBaseX + g_panX, by = kBaseY + g_panY;
    const float z = g_zoom;
    // pedestal: side, top, rim light
    const float prx = 230 * z, pry = 44 * z, ph = 46 * z;
    ellipse(bx, by + ph, prx, pry, rgba(16, 17, 24));
    g_r.rect((int)(bx - prx), (int)by, (int)(2 * prx), (int)ph, rgba(22, 23, 32));
    glow(bx, by + ph * 0.5f, prx * 1.05f, ph * 0.9f, g_acc, 40);
    ellipse(bx, by, prx, pry, rgba(44, 46, 60));
    ellipse(bx, by, prx * 0.97f, pry * 0.9f, rgba(36, 38, 50), 2.0f);
    glow(bx, by, prx * 1.25f, pry * 2.4f, g_acc, 46);
    // shadow on the pedestal: falls away from the light, stretched by the turn
    const float sw = 150 * z * (0.35f + 0.65f * std::fabs(std::cos(yaw)));
    glow(bx + std::sin(yaw) * 40 * z, by + 4 * z, sw, 22 * z, rgba(0, 0, 0), 170);
    // motes rising through the light
    for (Mote& m : g_motes) {
        m.y -= m.v;
        if (m.y < 140) m.y = 600, m.x = (float)(kBaseX - 300 + randomGet64() % 600);
        const float fade = std::min(1.0f, (m.y - 140) / 120.0f);
        glow(m.x + g_panX * 0.3f, m.y, m.r * 2.2f, m.r * 2.2f, mix(g_acc, rgba(255, 255, 255), 0.5f), (int)(m.a * fade * 160));
    }
    // the figure
    const gfx::Image* im = g_pics.full(o->id, o->dir);
    if (!im) im = g_pics.get(o->id, o->dir);   // not on the SD yet: queues the download
    im = sharpPicture(o->id, im);
    const float fh = 400 * z;
    if (im && im->ok()) {
        const float fw = fh * im->w / im->h;
        card3d(*im, &g_back, bx, by, std::cos(yaw) < 0 ? g_back.w * fh / g_back.h : fw, fh, yaw, pitch);
    } else {
        // no picture yet: the back stands in, front shows a note
        if (std::cos(yaw) < 0) card3d(g_back, &g_back, bx, by, g_back.w * fh / g_back.h, fh, yaw, pitch);
        else g_r.textCentered(g_dl.online() ? L("Bild wird geladen ...", "Loading picture ...") : L("Kein Bild (offline)", "No picture (offline)"), (int)bx, (int)(by - fh / 2), 22, cDim);
    }
    // title
    g_r.text(o->name, 40, 30, 32, cText, 760);
    g_r.text(seriesName(seriesOf(o->id)), 40, 76, 18, mix(g_acc, rgba(255, 255, 255), 0.35f), 600);
    if (collection::g_view.size() > 1) {
        const std::string pos = std::to_string(g_idx + 1) + " / " + std::to_string(collection::g_view.size());
        g_r.text(pos, gfx::W - 40 - g_r.textWidth(pos, 18), 36, 18, cDim);
    }
    if (g_gyro && g_gyroOk) badge(L("Bewegung an", "Motion on"), gfx::W - 40 - g_r.textWidth(L("Bewegung an", "Motion on"), 13) - 18, 66, g_acc, 13);
    drawFooter(std::string(kB) + L(" Zurück   ", " Back   ") + "R-Stick" + L(" Drehen   ", " Turn   ") + "L-Stick" + L(" Schieben   ", " Move   ") + kZL + kZR +
               " Zoom   " + kX + L(" Umdrehen   ", " Flip   ") + kY + L(" Zurücksetzen   ", " Reset   ") + kMinus + L(" Bewegung   ", " Motion   ") + "\uE0ED\uE0EE" +
               L(" Nächste", " Next"));
}

}  // namespace app::showcase
