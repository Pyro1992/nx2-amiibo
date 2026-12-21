// Overlay screenshot for all our libultrahand overlays (from NX2 Monitor 0.8.1).
//
// The system's screenshot does not show overlays on Switch 2 (Ultrahand takes the layer off the
// screen for the capture, since the capture fails with it on). So R3 (alone: the Ultrahand combo
// has R3 in it too) saves the overlay's own picture: the frame just drawn, RGBA4444 block linear,
// as a 32-bit BMP with alpha in sdmc:/config/<name>/shots/. The glass background is not in it.
//
// Use: OverlayShot::check(keysDown, keysHeld) in a Gui's handleInput, and draw the frame with
// OverlayShot::Frame (an OverlayFrame that saves the picture after drawing when asked).
#pragma once
#include <tesla.hpp>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

namespace OverlayShot {

inline bool g_req = false;
inline const char* g_name = "overlay";   // the folder in sdmc:/config/

inline bool check(u64 keysDown, u64 keysHeld) {
    if ((keysDown & KEY_RSTICK) && !(keysHeld & (KEY_L | KEY_R | KEY_ZL | KEY_ZR | KEY_DDOWN | KEY_DUP))) {
        g_req = true;
        return true;
    }
    return false;
}

inline void take(tsl::gfx::Renderer* r) {
    g_req = false;
    const u16* fb = static_cast<const u16*>(r->getCurrentFramebuffer());
    const u32 W = tsl::gfx::Renderer::physWidth(), H = tsl::gfx::Renderer::physHeight();
    if (!fb || !W || !H) return;
    char dir[96], path[160];
    std::snprintf(dir, sizeof(dir), "sdmc:/config/%s", g_name);
    mkdir("sdmc:/config", 0777);
    mkdir(dir, 0777);
    std::snprintf(dir, sizeof(dir), "sdmc:/config/%s/shots", g_name);
    mkdir(dir, 0777);
    const time_t now = time(nullptr);
    struct tm tmNow{};
    char stamp[32] = "0";
    if (!localtime_r(&now, &tmNow) || !std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmNow))
        std::snprintf(stamp, sizeof(stamp), "%lu", static_cast<unsigned long>(armGetSystemTick()));
    std::snprintf(path, sizeof(path), "%s/%s-%ux%u.bmp", dir, stamp, W, H);
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    const u32 hdr = 14 + 108, img = W * H * 4;
    u8 h[14 + 108] = {};
    auto put16 = [&](u32 o, u16 v) { std::memcpy(h + o, &v, 2); };
    auto put32 = [&](u32 o, u32 v) { std::memcpy(h + o, &v, 4); };
    h[0] = 'B';
    h[1] = 'M';
    put32(2, hdr + img);
    put32(10, hdr);
    put32(14, 108);
    put32(18, W);
    put32(22, static_cast<u32>(-static_cast<s32>(H)));   // top-down
    put16(26, 1);
    put16(28, 32);
    put32(30, 3);                                        // BI_BITFIELDS
    put32(34, img);
    put32(54, 0x00FF0000);
    put32(58, 0x0000FF00);
    put32(62, 0x000000FF);
    put32(66, 0xFF000000);
    put32(70, 0x57696E20);                               // 'Win ' (sRGB)
    std::fwrite(h, 1, hdr, f);
    static u8 row[1920 * 4];
    for (u32 y = 0; y < H; y++) {
        for (u32 x = 0; x < W && x < 1920; x++) {
            const u32 off = ((((y & 127) >> 4) + ((x >> 5) << 3) + ((y >> 7) * offsetWidthVar)) << 9) + ((y & 8) << 5) +
                            ((x & 16) << 3) + ((y & 6) << 4) + ((x & 8) << 1) + ((y & 1) << 3) + (x & 7);
            const u16 c = fb[off];
            u8* o = row + x * 4;
            o[2] = static_cast<u8>((c & 0xF) * 17);
            o[1] = static_cast<u8>(((c >> 4) & 0xF) * 17);
            o[0] = static_cast<u8>(((c >> 8) & 0xF) * 17);
            o[3] = static_cast<u8>(((c >> 12) & 0xF) * 17);
        }
        std::fwrite(row, 1, W * 4, f);
    }
    std::fclose(f);
}

/// An OverlayFrame that saves the picture right after it has drawn, when R3 asked for it
class Frame : public tsl::elm::OverlayFrame {
public:
    using tsl::elm::OverlayFrame::OverlayFrame;
    void draw(tsl::gfx::Renderer* r) override {
        tsl::elm::OverlayFrame::draw(r);
        if (g_req) take(r);
    }
};

}  // namespace OverlayShot
