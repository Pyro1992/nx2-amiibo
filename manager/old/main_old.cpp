// NX2 Amiibo Manager: puts the NX2 Amiibo game module into the kaiHEN mod folder of installed
// games (sdmc:/kaihen/contents/<id>/exefs/subsdkN) and takes it out again.
//
// - The module goes in as subsdk8 by default: SeedSwap's stand-in and most Switch 1 mods use
//   subsdk9, and kaiHEN renumbers every mod module into the next free slot anyway.
// - A module that is not ours is never touched without asking: replace it (the original is kept as
//   exefs/subsdkN.bak and put back when the module comes out), or install beside it. kaiHEN takes
//   "subsdk9.bak" for a plain file, not a module.
// - Which build goes in follows kaihen.ini: where kaiHEN's attach is off for the game, the build
//   that attaches itself.
#include <switch.h>
#include <lz4.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

#include "gfx.hpp"
#include "inflate.hpp"
#include "modules.h"
#include "amiibo_games.h"

using gfx::rgba;

namespace {

constexpr const char* kContents = "sdmc:/kaihen/contents";
constexpr const char* kIni = "sdmc:/kaihen/config/kaihen.ini";
constexpr const char* kMarker = "nx2amiibo.txt";
constexpr int kPreferredSlot = 8;

const uint32_t cBg = rgba(18, 20, 26), cPanel = rgba(30, 34, 43), cRow = rgba(37, 42, 53),
               cRowHi = rgba(48, 55, 70), cAccent = rgba(230, 60, 70), cText = rgba(235, 238, 245),
               cDim = rgba(140, 148, 165), cGreen = rgba(60, 170, 100), cYellow = rgba(215, 160, 40),
               cBlue = rgba(80, 160, 255), cGrey = rgba(70, 76, 92), cShade = rgba(0, 0, 0, 170);

const char* kA = "\uE0E0";
const char* kB = "\uE0E1";
const char* kX = "\uE0E2";
const char* kY = "\uE0E3";
const char* kPlus = "\uE0EF";

gfx::Renderer g_r;

// ---------------------------------------------------------------- files

bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

std::vector<u8> readAll(const std::string& p) {
    std::vector<u8> v;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return v;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0 && n < 64 * 1024 * 1024) {
        v.resize(n);
        if (fread(v.data(), 1, n, f) != (size_t)n) v.clear();
    }
    fclose(f);
    return v;
}

bool writeAll(const std::string& p, const void* d, size_t n) {
    const std::string tmp = p + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(d, 1, n, f) == n;
    if (fclose(f) != 0 || !ok) {
        remove(tmp.c_str());
        return false;
    }
    remove(p.c_str());
    return rename(tmp.c_str(), p.c_str()) == 0;
}

/// An NSO that holds the NX2 Amiibo block magic (any version, either build)
bool isOurs(const std::vector<u8>& f) {
    if (f.size() < 0x100 || std::memcmp(f.data(), "NSO0", 4) != 0) return false;
    u32 flags;
    std::memcpy(&flags, &f[0xC], 4);
    for (int s = 0; s < 3; s++) {
        u32 off, size, csize;
        std::memcpy(&off, &f[0x10 + s * 0x10], 4);
        std::memcpy(&size, &f[0x18 + s * 0x10], 4);
        std::memcpy(&csize, &f[0x60 + s * 4], 4);
        if (size > 16 * 1024 * 1024 || off >= f.size()) continue;
        std::vector<u8> seg(size);
        if (flags & (1u << s)) {
            if (off + (size_t)csize > f.size()) continue;
            if (LZ4_decompress_safe((const char*)&f[off], (char*)seg.data(), csize, size) != (int)size) continue;
        } else {
            if (off + (size_t)size > f.size()) continue;
            std::memcpy(seg.data(), &f[off], size);
        }
        if (std::search(seg.begin(), seg.end(), "NX2AMB01", "NX2AMB01" + 8) != seg.end()) return true;
    }
    return false;
}

// ---------------------------------------------------------------- kaihen.ini

/// kaiHEN's attach for a game: [game.<id>] attach, else [modules] attach, else off
bool kaihenAttach(u64 id) {
    FILE* f = fopen(kIni, "r");
    if (!f) return false;
    char want[64];
    std::snprintf(want, sizeof(want), "game.%016lx", id);
    bool global = false, inModules = false, inGame = false, haveGame = false, game = false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        std::string l(line);
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) l.pop_back();
        size_t b = l.find_first_not_of(" \t");
        if (b == std::string::npos || l[b] == ';' || l[b] == '#') continue;
        l = l.substr(b);
        if (l[0] == '[') {
            const std::string sec = l.substr(1, l.find(']') - 1);
            inModules = strcasecmp(sec.c_str(), "modules") == 0;
            inGame = strcasecmp(sec.c_str(), want) == 0;
            continue;
        }
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        k.erase(k.find_last_not_of(" \t") + 1);
        v.erase(0, v.find_first_not_of(" \t"));
        if (strcasecmp(k.c_str(), "attach") != 0) continue;
        const bool on = v == "1" || strcasecmp(v.c_str(), "true") == 0 || strcasecmp(v.c_str(), "on") == 0;
        if (inModules) global = on;
        if (inGame) {
            haveGame = true;
            game = on;
        }
    }
    fclose(f);
    return haveGame ? game : global;
}

// ---------------------------------------------------------------- games

enum class St { Off, On, Update };

struct Game {
    u64 appId = 0;
    std::string name;
    gfx::Image icon;
    // the mod folder
    std::string dir;
    St st = St::Off;
    int ourSlot = -1;
    std::vector<int> foreign;     // slots of modules that are not ours
    std::string backup;           // the module name we moved away for ours, from the marker
    bool selfAttach = false;      // kaiHEN's attach off: the build that attaches itself
    int amiibo = -1;              // in the amiibo game list: how many figures it reads (0: not counted); -1: not listed
};

int amiiboCount(u64 appId) {
    const u64 key = appId & 0x00FFFFFFFFFFF000ull;
    for (const AmiiboGame& a : kAmiiboGames)
        if (a.id == key) return a.amiibo;
    return -1;
}

std::vector<Game> g_games;
int g_cursor = 0, g_scroll = 0;
int g_filter = 0;   // 0 amiibo games (and those with the module), 1 all, 2 with the module
std::vector<int> g_view;
std::string g_status;
u64 g_statusUntil = 0;

void setStatus(const std::string& s) {
    g_status = s;
    g_statusUntil = armGetSystemTick() + armGetSystemTickFreq() * 4;
}

std::string modPath(const Game& g, int slot) { return g.dir + "/exefs/subsdk" + std::to_string(slot); }

const u8* wanted(const Game& g, size_t& n) {
    n = g.selfAttach ? kModAttach_len : kModNormal_len;
    return g.selfAttach ? kModAttach : kModNormal;
}

void scan(Game& g) {
    g.selfAttach = !kaihenAttach(g.appId & ~(u64)0xFFF);
    g.ourSlot = -1;
    g.foreign.clear();
    g.backup.clear();
    g.st = St::Off;
    for (int s = 0; s < 10; s++) {
        const std::string p = modPath(g, s);
        if (!exists(p)) continue;
        const std::vector<u8> f = readAll(p);
        if (isOurs(f)) {
            g.ourSlot = s;
            size_t n;
            const u8* w = wanted(g, n);
            g.st = f.size() == n && std::memcmp(f.data(), w, n) == 0 ? St::On : St::Update;
        } else {
            g.foreign.push_back(s);
        }
    }
    const std::vector<u8> m = readAll(g.dir + "/" + kMarker);
    const std::string t(m.begin(), m.end());
    const size_t b = t.find("backup=");
    if (b != std::string::npos) g.backup = t.substr(b + 7, t.find('\n', b) == std::string::npos ? std::string::npos : t.find('\n', b) - b - 7);
}

size_t cstrLen(const char* s, size_t max) {
    size_t n = 0;
    while (n < max && s[n]) n++;
    return n;
}

std::string nacpName(const NacpStruct& nacp) {
    static NacpLanguageEntry entries[32];
    int count = 16;
    if (nacp.titles_data_format == 1) {
        const auto& c = nacp.lang_data.compressed_data;
        const size_t n = rawinflate::raw(c.buffer, std::min<size_t>(c.buffer_size, sizeof(c.buffer)), entries, sizeof(entries));
        if (n < sizeof(NacpLanguageEntry)) return {};
        count = (int)(n / sizeof(NacpLanguageEntry));
    } else {
        std::memcpy(entries, nacp.lang_data.lang, sizeof(nacp.lang_data.lang));
    }
    static const int prefer[] = {4, 0, 1};   // German, American English, British English
    for (int i : prefer)
        if (i < count && entries[i].name[0]) return std::string(entries[i].name, cstrLen(entries[i].name, sizeof(entries[i].name)));
    for (int i = 0; i < count; i++)
        if (entries[i].name[0]) return std::string(entries[i].name, cstrLen(entries[i].name, sizeof(entries[i].name)));
    return {};
}

gfx::Image shrink(const unsigned char* d, int w, int h, int to) {
    gfx::Image im;
    const float s = std::max(1.0f, std::max((float)w / to, (float)h / to));
    im.w = std::max(1, (int)(w / s));
    im.h = std::max(1, (int)(h / s));
    im.px.resize(im.w * im.h);
    for (int y = 0; y < im.h; y++)
        for (int x = 0; x < im.w; x++) {
            const int x0 = (int)(x * s), x1 = std::max(x0 + 1, (int)((x + 1) * s));
            const int y0 = (int)(y * s), y1 = std::max(y0 + 1, (int)((y + 1) * s));
            unsigned acc[4] = {0, 0, 0, 0}, n = 0;
            for (int yy = y0; yy < y1 && yy < h; yy++)
                for (int xx = x0; xx < x1 && xx < w; xx++) {
                    const unsigned char* p = d + (yy * w + xx) * 4;
                    for (int c = 0; c < 4; c++) acc[c] += p[c];
                    n++;
                }
            uint8_t o[4];
            for (int c = 0; c < 4; c++) o[c] = n ? acc[c] / n : 0;
            std::memcpy(&im.px[y * im.w + x], o, 4);
        }
    return im;
}

void progress(const std::string& title, const std::string& line, int done, int total) {
    g_r.clear(cBg);
    const int w = 640, h = 180, x = (gfx::W - w) / 2, y = (gfx::H - h) / 2;
    g_r.rect(x, y, w, h, cPanel, 18);
    g_r.textCentered(title, gfx::W / 2, y + 22, 26, cText);
    g_r.textCentered(line, gfx::W / 2, y + 66, 18, cDim, w - 40);
    g_r.rect(x + 40, y + 110, w - 80, 22, rgba(50, 56, 70), 11);
    if (total > 0) g_r.rect(x + 40, y + 110, std::max(22, (w - 80) * done / total), 22, cAccent, 11);
    g_r.textCentered(std::to_string(done) + " / " + std::to_string(total), gfx::W / 2, y + 140, 16, cDim);
    g_r.present();
}

void loadGames() {
    std::vector<u64> ids;
    static NsApplicationRecord recs[64];
    s32 offset = 0, count = 0;
    while (R_SUCCEEDED(nsListApplicationRecord(recs, 64, offset, &count)) && count > 0) {
        for (s32 i = 0; i < count; i++) ids.push_back(recs[i].application_id);
        offset += count;
    }
    // Switch 2 games carry bigger icons than NsApplicationControlData's 128 KB (a cut JPEG does not decode): 2 MB.
    constexpr size_t kControlBytes = 2u << 20;
    auto* cd = (NsApplicationControlData*)malloc(kControlBytes);
    for (size_t i = 0; i < ids.size(); i++) {
        Game g;
        g.appId = ids[i];
        char d[96];
        std::snprintf(d, sizeof(d), "%s/%016lx", kContents, ids[i] & ~(u64)0xFFF);
        g.dir = d;
        g.amiibo = amiiboCount(ids[i]);
        u64 size = 0;
        if (cd && (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, ids[i], cd, kControlBytes, &size)) ||
                   R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_CacheOnly, ids[i], cd, kControlBytes, &size))) &&
            size >= sizeof(NacpStruct)) {
            g.name = nacpName(cd->nacp);
            if (size > sizeof(NacpStruct)) {
                int w, h, ch;
                unsigned char* px = stbi_load_from_memory(cd->icon, (int)std::min<u64>(size - sizeof(NacpStruct), kControlBytes - sizeof(NacpStruct)), &w, &h, &ch, 4);
                if (px) {
                    g.icon = shrink(px, w, h, 160);
                    stbi_image_free(px);
                }
            }
        }
        if (g.name.empty()) {
            char n[32];
            std::snprintf(n, sizeof(n), "%016lX", ids[i]);
            g.name = n;
        }
        scan(g);
        progress("Spiele werden gelesen", g.name, (int)i + 1, (int)ids.size());
        g_games.push_back(std::move(g));
    }
    free(cd);
    std::sort(g_games.begin(), g_games.end(), [](const Game& a, const Game& b) { return strcasecmp(a.name.c_str(), b.name.c_str()) < 0; });
}

void rebuildView() {
    g_view.clear();
    for (int i = 0; i < (int)g_games.size(); i++)
        if (g_filter == 1 || g_games[i].st != St::Off || (g_filter == 0 && g_games[i].amiibo >= 0)) g_view.push_back(i);
    g_cursor = std::min(g_cursor, std::max(0, (int)g_view.size() - 1));
    g_scroll = std::min(g_scroll, g_cursor);
}

// ---------------------------------------------------------------- install / remove

bool writeMarker(const Game& g, int slot, const std::string& backup) {
    char t[160];
    std::snprintf(t, sizeof(t), "NX2 Amiibo Manager\nslot=subsdk%d\nbackup=%s\n", slot, backup.c_str());
    return writeAll(g.dir + "/" + kMarker, t, std::strlen(t));
}

std::string install(Game& g, int slot, bool replaceForeign) {
    mkdir(kContents, 0777);
    mkdir(g.dir.c_str(), 0777);
    mkdir((g.dir + "/exefs").c_str(), 0777);
    std::string backup = g.backup;
    if (replaceForeign && exists(modPath(g, slot))) {
        // subsdkN.bak, or subsdkN.bak2... when an older backup is there already
        std::string bak = modPath(g, slot) + ".bak";
        for (int i = 2; exists(bak); i++) bak = modPath(g, slot) + ".bak" + std::to_string(i);
        if (rename(modPath(g, slot).c_str(), bak.c_str()) != 0) return "Sicherung fehlgeschlagen";
        backup = bak.substr(bak.rfind('/') + 1);
    }
    size_t n;
    const u8* d = wanted(g, n);
    if (!writeAll(modPath(g, slot), d, n)) return "Schreiben fehlgeschlagen (SD-Karte?)";
    writeMarker(g, slot, backup);
    return "";
}

std::string uninstall(Game& g) {
    if (g.ourSlot >= 0 && remove(modPath(g, g.ourSlot).c_str()) != 0) return "Löschen fehlgeschlagen";
    // the original back: the marker's backup, else a subsdkN.bak of our slot
    std::string bak = g.backup;
    if (bak.empty() && g.ourSlot >= 0 && exists(modPath(g, g.ourSlot) + ".bak")) bak = "subsdk" + std::to_string(g.ourSlot) + ".bak";
    if (!bak.empty()) {
        const std::string src = g.dir + "/exefs/" + bak, dst = g.dir + "/exefs/" + bak.substr(0, bak.find('.'));
        if (exists(src) && !exists(dst) && rename(src.c_str(), dst.c_str()) != 0) return "Wiederherstellen fehlgeschlagen";
    }
    remove((g.dir + "/" + kMarker).c_str());
    rmdir((g.dir + "/exefs").c_str());   // only if empty
    rmdir(g.dir.c_str());
    return "";
}

// ---------------------------------------------------------------- drawing

constexpr int kRows = 6, kRowH = 92, kListX = 24, kListY = 96, kListW = 800;
constexpr int kPanelX = kListX + kListW + 20;

void pill(const std::string& t, int rx, int y, uint32_t c) {
    const int w = g_r.textWidth(t, 18) + 28;
    g_r.rect(rx - w, y, w, 34, c, 17);
    g_r.text(t, rx - w + 14, y + 6, 18, cText);
}

const char* stText(const Game& g) {
    switch (g.st) {
        case St::On: return "An";
        case St::Update: return "Update";
        default: return "Aus";
    }
}

void drawIcon(const Game& g, int x, int y, int s) {
    if (g.icon.ok()) {
        g_r.image(g.icon, x, y, s, s);
    } else {
        g_r.rect(x, y, s, s, cGrey, 10);
        g_r.textCentered(g.name.substr(0, 1), x + s / 2, y + s / 2 - s / 5, s * 2 / 5, cDim);
    }
}


void draw() {
    g_r.clear(cBg);
    g_r.rect(0, 0, gfx::W, 80, cPanel);
    g_r.rect(0, 78, gfx::W, 2, cAccent);
    g_r.text("NX2 Amiibo Manager", 28, 18, 34, cText);
    int on = 0;
    for (auto& g : g_games) on += g.st != St::Off;
    const std::string s = std::to_string(g_games.size()) + " Spiele, Modul in " + std::to_string(on);
    g_r.text(s, gfx::W - 28 - g_r.textWidth(s, 20), 30, 20, cDim);

    for (int r = 0; r < kRows; r++) {
        const int vi = g_scroll + r;
        if (vi >= (int)g_view.size()) break;
        const Game& g = g_games[g_view[vi]];
        const int y = kListY + r * (kRowH + 8);
        const bool cur = vi == g_cursor;
        g_r.rect(kListX, y, kListW, kRowH, cur ? cRowHi : cRow, 14);
        if (cur) g_r.rect(kListX, y + 10, 5, kRowH - 20, cBlue, 2);
        drawIcon(g, kListX + 14, y + 10, 72);
        g_r.text(g.name, kListX + 102, y + 16, 24, cText, kListW - 280);
        char id[40];
        std::snprintf(id, sizeof(id), "%016lX", g.appId);
        int sx = kListX + 102;
        if (g.amiibo >= 0) {
            g_r.rect(sx, y + 52, 76, 24, rgba(40, 80, 140), 12);
            g_r.textCentered("amiibo", sx + 38, y + 55, 15, cText);
            sx += 88;
        }
        std::string sub = id;
        if (!g.foreign.empty()) sub += "   anderes Modul vorhanden";
        g_r.text(sub, sx, y + 54, 16, cDim, kListW - 280 - (sx - kListX - 102));
        pill(stText(g), kListX + kListW - 18, y + 29, g.st == St::On ? cGreen : g.st == St::Update ? cYellow : cGrey);
    }
    if (g_view.empty())
        g_r.textCentered(g_filter == 2 ? "Noch in keinem Spiel installiert" : g_filter == 0 ? "Keine amiibo-Spiele gefunden (X: alle zeigen)" : "Keine Spiele gefunden", kListX + kListW / 2, 300, 22, cDim);
    const int total = (int)g_view.size();
    if (total > kRows) {
        const int th = kRows * (kRowH + 8) - 8, bh = std::max(30, th * kRows / total);
        const int by = kListY + (th - bh) * g_scroll / std::max(1, total - kRows);
        g_r.rect(kListX + kListW + 6, kListY, 4, th, rgba(45, 50, 62), 2);
        g_r.rect(kListX + kListW + 6, by, 4, bh, cDim, 2);
    }

    // details
    const int px = kPanelX, pw = gfx::W - kPanelX - 20, py = kListY, ph = kRows * (kRowH + 8) - 8;
    g_r.rect(px, py, pw, ph, cPanel, 16);
    if (!g_view.empty()) {
        const Game& g = g_games[g_view[g_cursor]];
        drawIcon(g, px + (pw - 160) / 2, py + 18, 160);
        g_r.textCentered(g.name, px + pw / 2, py + 190, 22, cText, pw - 30);
        int ty = py + 236;
        auto row = [&](const char* k, const std::string& v) {
            g_r.text(k, px + 18, ty, 16, cDim);
            g_r.text(v, px + 110, ty, 16, cText, pw - 125);
            ty += 26;
        };
        char id[40];
        std::snprintf(id, sizeof(id), "%016lx", g.appId & ~(u64)0xFFF);
        row("Ordner", id);
        row("amiibo", g.amiibo > 0 ? "ja, " + std::to_string(g.amiibo) + " Figuren" : g.amiibo == 0 ? "ja" : "nicht in der Liste");
        row("Modul", g.ourSlot >= 0 ? "subsdk" + std::to_string(g.ourSlot) + (g.st == St::Update ? " (alt)" : "") : "-");
        row("Variante", g.selfAttach ? "hängt sich selbst an" : "über kaiHEN attach");
        std::string f;
        for (int sl : g.foreign) f += (f.empty() ? "subsdk" : ", subsdk") + std::to_string(sl);
        row("Andere", f.empty() ? "-" : f);
        if (!g.backup.empty()) row("Gesichert", g.backup);
        ty += 10;
        const char* hint = g.st == St::Off ? "A: Modul installieren" : g.st == St::Update ? "A: Modul aktualisieren" : "A: Modul entfernen";
        g_r.textCentered(hint, px + pw / 2, ty, 18, cBlue);
        g_r.textCentered("Wirkt beim nächsten Spielstart", px + pw / 2, ty + 28, 15, cDim);
    }

    const int fy = gfx::H - 52;
    g_r.rect(0, fy, gfx::W, 52, cPanel);
    std::string hints = std::string(kA) + " An / Aus   " + kX + (g_filter == 0 ? " Zeigen: amiibo-Spiele   " : g_filter == 1 ? " Zeigen: alle   " : " Zeigen: aktive   ") + kY +
                        " Alle aktualisieren   " + kPlus + " Beenden";
    g_r.text(hints, 28, fy + 14, 20, cText);
    if (!g_status.empty() && armGetSystemTick() < g_statusUntil) {
        const int w = g_r.textWidth(g_status, 20) + 40;
        g_r.rect((gfx::W - w) / 2, fy - 56, w, 44, rgba(0, 0, 0, 220), 22);
        g_r.textCentered(g_status, gfx::W / 2, fy - 45, 20, cText);
    }
}

/// A choice box; returns the index picked, or -1 for B
int choose(const std::string& title, const std::vector<std::string>& lines, const std::vector<std::string>& opts, PadState& pad) {
    int sel = 0;
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 d = padGetButtonsDown(&pad);
        if (d & HidNpadButton_B) return -1;
        if (d & HidNpadButton_A) return sel;
        if (d & HidNpadButton_AnyUp) sel = (sel + (int)opts.size() - 1) % (int)opts.size();
        if (d & HidNpadButton_AnyDown) sel = (sel + 1) % (int)opts.size();
        draw();
        g_r.rect(0, 0, gfx::W, gfx::H, cShade);
        const int w = 720, h = 120 + (int)lines.size() * 28 + (int)opts.size() * 58, x = (gfx::W - w) / 2, y = (gfx::H - h) / 2;
        g_r.rect(x, y, w, h, cPanel, 18);
        g_r.textCentered(title, gfx::W / 2, y + 22, 26, cText, w - 40);
        int ty = y + 68;
        for (auto& l : lines) {
            g_r.textCentered(l, gfx::W / 2, ty, 18, cDim, w - 40);
            ty += 28;
        }
        ty += 10;
        for (int i = 0; i < (int)opts.size(); i++) {
            g_r.rect(x + 40, ty, w - 80, 46, i == sel ? cRowHi : cRow, 12);
            if (i == sel) g_r.rect(x + 40, ty + 8, 5, 30, cBlue, 2);
            g_r.textCentered(opts[i], gfx::W / 2, ty + 11, 20, cText, w - 120);
            ty += 58;
        }
        g_r.textCentered(std::string(kA) + " Wählen    " + kB + " Abbrechen", gfx::W / 2, y + h - 32, 16, cDim);
        g_r.present();
        svcSleepThread(16'000'000);
    }
    return -1;
}

void toggle(Game& g, PadState& pad) {
    std::string err;
    if (g.st == St::On) {
        err = uninstall(g);
        const bool hadBak = !g.backup.empty();
        scan(g);
        setStatus(err.empty() ? g.name + ": Modul entfernt" + (hadBak ? ", Original wiederhergestellt" : "") : err);
        return;
    }
    if (g.st == St::Update) {
        err = install(g, g.ourSlot, false);
        scan(g);
        setStatus(err.empty() ? g.name + ": Modul aktualisiert" : err);
        return;
    }
    int slot = kPreferredSlot;
    bool replace = false;
    if (!g.foreign.empty()) {
        // the lowest free slot for "beside it" (kaiHEN renumbers anyway)
        auto taken = [&](int s) { return std::find(g.foreign.begin(), g.foreign.end(), s) != g.foreign.end(); };
        int free = -1;
        if (!taken(kPreferredSlot)) free = kPreferredSlot;
        for (int s = kPreferredSlot - 1; free < 0 && s >= 0; s--)
            if (!taken(s)) free = s;
        if (free < 0 && !taken(9)) free = 9;
        std::string list;
        for (int s : g.foreign) list += (list.empty() ? "subsdk" : ", subsdk") + std::to_string(s);
        const std::string ss = list.substr(list.rfind("subsdk"));
        const int target = std::stoi(ss.substr(6));
        std::vector<std::string> opts{"Ersetzen, Original als " + ss + ".bak sichern"};
        if (free >= 0) opts.push_back("Daneben installieren (beide laufen)");
        const int c = choose("Hier liegt schon ein Modul",
                             {g.name, "Vorhanden: " + list + " (z. B. SeedSwap oder ein anderer Mod)",
                              "Beim Ausschalten kommt das Original automatisch zurück."},
                             opts, pad);
        if (c < 0) return;
        if (c == 0) {
            slot = target;
            replace = true;
        } else {
            slot = free;
        }
    }
    err = install(g, slot, replace);
    scan(g);
    setStatus(err.empty() ? g.name + ": Modul installiert" + (replace ? ", Original gesichert (.bak)" : "") : err);
}

void updateAll() {
    int n = 0, failed = 0;
    for (auto& g : g_games)
        if (g.st == St::Update) {
            if (install(g, g.ourSlot, false).empty()) n++;
            else failed++;
            scan(g);
        }
    setStatus(n || failed ? std::to_string(n) + " aktualisiert" + (failed ? ", " + std::to_string(failed) + " fehlgeschlagen" : "")
                          : "Alles aktuell");
}

void move(int d) {
    if (g_view.empty()) return;
    g_cursor = std::clamp(g_cursor + d, 0, (int)g_view.size() - 1);
    if (g_cursor < g_scroll) g_scroll = g_cursor;
    if (g_cursor >= g_scroll + kRows) g_scroll = g_cursor - kRows + 1;
}

}  // namespace

int main(int, char**) {
    PadState pad;
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&pad);
    if (!g_r.init()) return 1;

    const bool ns = R_SUCCEEDED(nsInitialize());
    if (ns) loadGames();
    rebuildView();
    if (!ns) setStatus("ns nicht erreichbar: keine Spieleliste");

    u64 heldSince = 0, lastRepeat = 0;
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad);
        if (down & HidNpadButton_Plus) break;
        const u64 dirs = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
        const u64 now = armGetSystemTick(), freq = armGetSystemTickFreq();
        u64 step = down & dirs;
        if (held & dirs) {
            if (down & dirs) heldSince = now;
            else if (now - heldSince > freq * 35 / 100 && now - lastRepeat > freq * 6 / 100) {
                step = held & dirs;
                lastRepeat = now;
            }
        }
        if (step & HidNpadButton_AnyUp) move(-1);
        if (step & HidNpadButton_AnyDown) move(1);
        if (step & HidNpadButton_AnyLeft) move(-kRows);
        if (step & HidNpadButton_AnyRight) move(kRows);
        if ((down & HidNpadButton_A) && !g_view.empty()) {
            toggle(g_games[g_view[g_cursor]], pad);
            if (g_filter == 2) rebuildView();
        }
        if (down & HidNpadButton_X) {
            g_filter = (g_filter + 1) % 3;
            g_cursor = g_scroll = 0;
            rebuildView();
        }
        if (down & HidNpadButton_Y) updateAll();
        draw();
        g_r.present();
        svcSleepThread(16'000'000);
    }
    if (ns) nsExit();
    g_r.exit();
    return 0;
}
