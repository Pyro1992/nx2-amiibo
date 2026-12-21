// Tab "Spiele": puts the NX2 Amiibo game module into the kaiHEN mod folder of installed games
// (sdmc:/kaihen/contents/<id>/exefs/subsdkN) and takes it out again.
//
// - The module goes in as subsdk8 by default: SeedSwap's stand-in and most Switch 1 mods use
//   subsdk9, and kaiHEN renumbers every mod module into the next free slot anyway.
// - A module that is not ours is never touched without asking: replace it (the original is kept as
//   exefs/subsdkN.bak and put back when the module comes out), or install beside it. kaiHEN takes
//   "subsdk9.bak" for a plain file, not a module.
// - Which build goes in follows kaihen.ini: where kaiHEN's attach is off for the game, the build
//   that attaches itself; with the expert setting "FPS-Zähler" that build with kaiHEN's frame
//   counter and core sampler (kaiHEN gives its own subsdk_fps only to 04... games with attach on).
#pragma once
#include <functional>
#include <lz4.h>
#include "common.hpp"
#include "inflate.hpp"
#include "modules.h"
#include "amiibo_games.h"

namespace app::games {

constexpr const char* kContents = "sdmc:/kaihen/contents";
constexpr const char* kIni = "sdmc:/kaihen/config/kaihen.ini";
constexpr const char* kMarker = "nx2amiibo.txt";
constexpr int kPreferredSlot = 8;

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


std::string modPath(const Game& g, int slot) { return g.dir + "/exefs/subsdk" + std::to_string(slot); }

const u8* wanted(const Game& g, size_t& n) {
    if (g.selfAttach && g_fpsModule) {
        n = kModAttachFps_len;
        return kModAttachFps;
    }
    n = g.selfAttach ? kModAttach_len : kModNormal_len;
    return g.selfAttach ? kModAttach : kModNormal;
}

void scan(Game& g) {
    // kaiHEN adds its attach module to Switch 2 games (04...) only (layeredfs/codefs_mount.cpp:
    // "(requested_program_id >> 56) == 0x04"): Switch 1 games always get the build that attaches itself.
    g.selfAttach = (g.appId >> 56) != 0x04 || !kaihenAttach(g.appId & ~(u64)0xFFF);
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
                    g.icon = shrink(px, w, h, 240);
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
        progress(L("Spiele werden gelesen", "Reading games"), g.name, (int)i + 1, (int)ids.size());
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
        if (rename(modPath(g, slot).c_str(), bak.c_str()) != 0) return L("Sicherung fehlgeschlagen", "Backup failed");
        backup = bak.substr(bak.rfind('/') + 1);
    }
    size_t n;
    const u8* d = wanted(g, n);
    if (!writeAll(modPath(g, slot), d, n)) return L("Schreiben fehlgeschlagen (SD-Karte?)", "Writing failed (SD card?)");
    writeMarker(g, slot, backup);
    return "";
}

std::string uninstall(Game& g) {
    if (g.ourSlot >= 0 && remove(modPath(g, g.ourSlot).c_str()) != 0) return L("Löschen fehlgeschlagen", "Delete failed");
    // the original back: the marker's backup, else a subsdkN.bak of our slot
    std::string bak = g.backup;
    if (bak.empty() && g.ourSlot >= 0 && exists(modPath(g, g.ourSlot) + ".bak")) bak = "subsdk" + std::to_string(g.ourSlot) + ".bak";
    if (!bak.empty()) {
        const std::string src = g.dir + "/exefs/" + bak, dst = g.dir + "/exefs/" + bak.substr(0, bak.find('.'));
        if (exists(src) && !exists(dst) && rename(src.c_str(), dst.c_str()) != 0) return L("Wiederherstellen fehlgeschlagen", "Restore failed");
    }
    remove((g.dir + "/" + kMarker).c_str());
    rmdir((g.dir + "/exefs").c_str());   // only if empty
    rmdir(g.dir.c_str());
    return "";
}


/// Switch 2 games (and the Switch 2 Editions) have ids 04..., Switch 1 games 01...
inline bool isSwitch2(u64 appId) { return (appId >> 56) == 0x04; }

void draw();

void toggle(Game& g) {
    std::string err;
    if (g.st == St::On) {
        err = uninstall(g);
        const bool hadBak = !g.backup.empty();
        scan(g);
        toast(err.empty() ? g.name + L(": Modul entfernt", ": module removed") + (hadBak ? L(", Original wiederhergestellt", ", original restored") : "") : err);
        return;
    }
    if (g.st == St::Update) {
        err = install(g, g.ourSlot, false);
        scan(g);
        toast(err.empty() ? g.name + L(": Modul aktualisiert", ": module updated") : err);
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
        std::vector<std::string> opts{L("Ersetzen, Original als ", "Replace, keep the original as ") + ss + ".bak sichern"};
        if (free >= 0) opts.push_back(L("Daneben installieren (beide laufen)", "Install beside it (both run)"));
        const int c = choose(L("Hier liegt schon ein Modul", "There is a module here already"),
                             {g.name, L("Vorhanden: ", "Present: ") + list + L(" (z. B. SeedSwap oder ein anderer Mod)", " (e.g. SeedSwap or another mod)"),
                              L("Beim Ausschalten kommt das Original automatisch zurück.", "Switching it off brings the original back automatically.")},
                             opts, [] { draw(); });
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
    toast(err.empty() ? g.name + L(": Modul installiert", ": module installed") + (replace ? ", Original gesichert (.bak)" : "") : err);
}

/// After the FPS setting changed: rescans the games (if loaded) and offers to switch the installed
/// self-attach games to the other build. Returns how many are switched.
int switchFpsBuild(const std::function<void()>& redraw) {
    if (g_games.empty()) return 0;
    int affected = 0;
    for (auto& g : g_games) {
        scan(g);
        if (g.selfAttach && g.st == St::Update) affected++;
    }
    if (!affected) return 0;
    const int c = choose(L("Installierte Module umstellen?", "Switch installed modules?"),
                         {std::to_string(affected) + L(" Spiele haben das Modul, das sich selbst anhängt.", " games have the module that attaches itself."),
                          L("Später geht es auch im Tab Spiele mit Y.", "You can also do it later in the Games tab with Y.")},
                         {L("Jetzt umstellen", "Switch now"), L("Später", "Later")}, redraw);
    if (c != 0) return 0;
    int n = 0;
    for (auto& g : g_games)
        if (g.selfAttach && g.st == St::Update) {
            if (install(g, g.ourSlot, false).empty()) n++;
            scan(g);
        }
    return n;
}

void updateAll() {
    int n = 0, failed = 0;
    for (auto& g : g_games)
        if (g.st == St::Update) {
            if (install(g, g.ourSlot, false).empty()) n++;
            else failed++;
            scan(g);
        }
    toast(n || failed ? std::to_string(n) + L(" aktualisiert", " updated") + (failed ? ", " + std::to_string(failed) + L(" fehlgeschlagen", " failed") : "")
                          : L("Alles aktuell", "Everything up to date"));
}


}  // namespace app::games
