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
#include <cctype>
#include <functional>
#include <lz4.h>
#include <kaihen.h>
#include "common.hpp"
#include "inflate.hpp"
#include "modules.h"
#include "amiibo_games.h"

namespace app::games {

constexpr const char* kContents = "sdmc:/kaihen/contents";
constexpr const char* kIni = "sdmc:/kaihen/config/kaihen.ini";
constexpr const char* kMarker = "nx2amiibo.txt";
constexpr int kPreferredSlot = 8;

/// Lite Salt counts the frames of every game: a second counter must not hook the same functions
bool liteSalt() { return exists("sdmc:/kaihen/plugins/lite-salt/lite-salt.nso") && exists("sdmc:/SaltySD/core.nso"); }

/// An NSO with @p needle in one of its (unpacked) segments
bool nsoContains(const std::vector<u8>& f, const std::string& needle) {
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
        if (std::search(seg.begin(), seg.end(), needle.begin(), needle.end()) != seg.end()) return true;
    }
    return false;
}

/// An NSO that holds the NX2 Amiibo block magic (any version, any build)
bool isOurs(const std::vector<u8>& f) { return nsoContains(f, "NX2AMB01"); }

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

/// The figures per game from kCompatFile (Settings: update the amiibo database), read once
std::map<u64, int> g_compat;
bool g_compatRead = false;
int amiiboCount(u64 appId) {
    const u64 key = appId & 0x00FFFFFFFFFFF000ull;
    if (!g_compatRead) {
        g_compatRead = true;
        g_compat.clear();
        const std::string t = readText(kCompatFile);
        for (size_t p = 0; p < t.size() && t[p] == 'G';) {   // the games come first
            const size_t e = std::min(t.find('\n', p), t.size());
            if (e - p > 19) g_compat[std::strtoull(t.substr(p + 2, 16).c_str(), nullptr, 16)] = (int)((e - p - 19) / 17);
            p = e + 1;
        }
    }
    if (const auto it = g_compat.find(key); it != g_compat.end()) return it->second;
    for (const AmiiboGame& a : kAmiiboGames)
        if (a.id == key) return a.amiibo;
    return -1;
}

std::vector<Game> g_games;

/// After the updater saved a new kCompatFile
void forgetCompat() {
    g_compatRead = false;
    for (Game& g : g_games) g.amiibo = amiiboCount(g.appId);
}

int g_cursor = 0, g_scroll = 0;
int g_filter = 0;   // 0 amiibo games (and those with the module), 1 all, 2 with the module
std::vector<int> g_view;


std::string modPath(const Game& g, int slot) { return g.dir + "/exefs/subsdk" + std::to_string(slot); }

const u8* wanted(const Game& g, size_t& n) {
    if (g.selfAttach && g_fpsModule && !liteSalt()) {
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

extern St g_global;   // the module for all games (below)

void toggle(Game& g) {
    std::string err;
    // global on: a leftover per-game module (it has priority) can only be taken out
    if (g_global != St::Off && g.ourSlot >= 0) {
        err = uninstall(g);
        scan(g);
        toast(err.empty() ? g.name + L(": Einzelmodul entfernt, jetzt global", ": per-game module removed, global now") : err);
        return;
    }
    if (g_global != St::Off) {
        toast(L("Das globale Modul gilt schon für alle Spiele (Minus: pro Spiel)", "The global module covers all games already (Minus: per game)"));
        return;
    }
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

// ---------------------------------------------------------------- one module for every game

// kaiHEN 1.0.0 adds a folder's core.nso to every 64-bit game that starts, Switch 1 or 2, while a
// plugin asks for it (HenHomebrewCommand_AddGameModules). Our plugin does only that. The module is
// one build for both consoles' games (module: GLOBAL=1). exceptions.txt leaves single games out.
constexpr const char* kPluginName = "nx2-amiibo";
constexpr const char* kPluginDir = "sdmc:/kaihen/plugins/nx2-amiibo";
constexpr const char* kPluginFile = "sdmc:/kaihen/plugins/nx2-amiibo/nx2-amiibo.nso";
constexpr const char* kGlobalDir = "sdmc:/config/nx2-amiibo/module";
constexpr const char* kGlobalFile = "sdmc:/config/nx2-amiibo/module/core.nso";
constexpr const char* kGlobalExcludeFile = "sdmc:/config/nx2-amiibo/module/exceptions.txt";
constexpr const char* kHen = "sdmc:/kaihen/bin/hen/main";
// up to 1.2.1, for a kaiHEN built with ouncebrew/kaihen#54, which was never merged
constexpr const char* kOldGlobal[2] = {"sdmc:/kaihen/subsdks/nx2-amiibo.nso", "sdmc:/kaihen/subsdks-sw1/nx2-amiibo.nso"};

St g_global = St::Off;

void scanGlobal() {
    const auto same = [](const char* p, const unsigned char* d, size_t n) {
        const std::vector<u8> f = readAll(p);
        return f.size() == n && std::memcmp(f.data(), d, n) == 0;
    };
    if (exists(kGlobalFile) && exists(kPluginFile))
        g_global = same(kGlobalFile, kModGlobal, kModGlobal_len) && same(kPluginFile, kPlugin, kPlugin_len) ? St::On : St::Update;
    else
        g_global = exists(kOldGlobal[0]) || exists(kOldGlobal[1]) ? St::Update : St::Off;
}

/// The kaiHEN on the SD card can add modules to games (1.0.0)
bool kaihenHasGlobal() { return nsoContains(readAll(kHen), "/exceptions.txt"); }

/// Has HEN run the plugin's action and waits for its end, up to 8 s
bool pluginAction(HenPluginAction action) {
    Service ro{}, hen{};
    if (R_FAILED(kaihenGetRoSession(&ro)) || R_FAILED(kaihenOpenHomebrewSession(&ro, &hen))) return false;
    HenPluginName name{};
    std::strncpy(name.name, kPluginName, sizeof(name.name) - 1);
    HenPluginActionStatus st{};
    bool ok = R_SUCCEEDED(henRunPluginAction(&hen, &name, action));
    for (int i = 0; ok && i < 80; i++) {
        svcSleepThread(100'000'000);
        if (R_FAILED(henGetPluginActionStatus(&hen, &st)) || st.phase == HenPluginActionPhase_Finished) break;
    }
    ok = ok && st.phase == HenPluginActionPhase_Finished && R_SUCCEEDED(st.result);
    serviceClose(&hen);
    return ok;
}

void removeOldGlobal() {
    for (const char* p : kOldGlobal) {
        if (exists(p)) remove(p);
        rmdir(std::string(p).substr(0, std::string(p).rfind('/')).c_str());   // only if empty
    }
}

bool removeGlobal() {
    if (exists(kPluginFile)) pluginAction(HenPluginAction_Stop);
    bool ok = true;
    for (const char* p : {kPluginFile, "sdmc:/kaihen/plugins/nx2-amiibo/nx2-amiibo.nsp", kGlobalFile})   // (.nsp: kaiHEN's package of it)
        if (exists(p)) ok &= remove(p) == 0;
    rmdir(kPluginDir);   // only if empty
    removeOldGlobal();
    return ok;
}

bool writeGlobal() {
    mkdir("sdmc:/config/nx2-amiibo", 0777);
    mkdir(kGlobalDir, 0777);
    mkdir("sdmc:/kaihen/plugins", 0777);
    mkdir(kPluginDir, 0777);
    if (!writeAll(kGlobalFile, kModGlobal, kModGlobal_len) || !writeAll(kPluginFile, kPlugin, kPlugin_len)) return false;
    removeOldGlobal();
    return true;
}

int perGameLeft() {
    int n = 0;
    for (auto& g : g_games) n += g.ourSlot >= 0;
    return n;
}

/// Takes every per-game module out (backed up originals come back). Returns how many could not be removed.
int removePerGame() {
    int failed = 0;
    for (auto& g : g_games)
        if (g.ourSlot >= 0) {
            if (!uninstall(g).empty()) failed++;
            scan(g);
        }
    return failed;
}

/// The slot for our module in a game that has none of ours: beside other mods' modules, never over them
int freeSlot(const Game& g) {
    auto taken = [&](int s) { return std::find(g.foreign.begin(), g.foreign.end(), s) != g.foreign.end(); };
    for (int s = kPreferredSlot; s >= 0; s--)
        if (!taken(s)) return s;
    return taken(9) ? -1 : 9;
}

/// Every game to the global module
void allGlobal() {
    if (!kaihenHasGlobal()) {
        choose(L("Dieses kaiHEN kann das noch nicht", "This kaiHEN cannot do that yet"),
               {L("Ein Modul für alle Spiele braucht kaiHEN 1.0.0 oder neuer.", "One module for all games needs kaiHEN 1.0.0 or newer."),
                L("Pro Spiel funktioniert alles wie bisher.", "Per game, everything works as before.")},
               {"OK"}, [] { draw(); });
        return;
    }
    const bool wasOff = g_global == St::Off;
    if (!writeGlobal()) {
        if (wasOff) removeGlobal();
        scanGlobal();
        toast(L("Schreiben fehlgeschlagen (SD-Karte?)", "Writing failed (SD card?)"));
        return;
    }
    const int failed = removePerGame();
    scanGlobal();
    if (!pluginAction(HenPluginAction_Restart)) {
        choose(L("Fast fertig: Konsole neu starten", "Almost done: restart the console"),
               {L("Alles ist auf der SD-Karte, aber das Plugin ließ sich nicht sofort starten.", "Everything is on the SD card, but the plugin could not be started right away."),
                L("Nach einem Neustart mit kaiHEN läuft es von selbst.", "It runs by itself after a restart with kaiHEN.")},
               {"OK"}, [] { draw(); });
        return;
    }
    toast(failed ? L("Global an, Einzelmodule nicht entfernt: ", "Global on, per-game modules not removed: ") + std::to_string(failed)
                 : std::string(L("Alle Spiele nutzen jetzt das globale Modul", "All games use the global module now")));
}

/// Every amiibo game gets a module of its own; the global one goes
void allPerGame() {
    int n = 0, failed = 0;
    for (auto& g : g_games) {
        if (g.amiibo < 0 && g.ourSlot < 0) continue;
        if (g.st != St::On) {
            const int slot = g.ourSlot >= 0 ? g.ourSlot : freeSlot(g);
            const bool ok = slot >= 0 && install(g, slot, false).empty();
            scan(g);
            if (!ok) {
                failed++;
                continue;
            }
        }
        n++;
    }
    // a game that got none keeps the global module
    if (!failed && !removeGlobal()) failed++;
    scanGlobal();
    toast(L("Pro Spiel: Modul in ", "Per game: module in ") + std::to_string(n) + L(" Spielen", " games") +
          (failed ? ", " + std::to_string(failed) + L(" fehlgeschlagen", " failed") : ""));
}

/// Back to how it was before NX2 Amiibo: no module anywhere, backed up originals back in place
void allOff() {
    int failed = removePerGame();
    if (!removeGlobal()) failed++;
    scanGlobal();
    toast(failed ? L("Nicht alles entfernt, fehlgeschlagen: ", "Not all removed, failed: ") + std::to_string(failed)
                 : std::string(L("Alles entfernt: kein Spiel hat mehr ein Modul", "All removed: no game has a module any more")));
}

// ------------------------------------------------ per-game opt-out from the global module

// kaiHEN reads the module folder's exceptions.txt when a game starts. A line "X<16 hex title id>"
// keeps the module out of that title, the rest of the line is a note. Lets one game (e.g. an Ounce
// port that crashes on an added module) run without it while all other games keep it.

std::vector<u64> g_excluded;

std::vector<std::string> excludeLines() {
    const std::vector<u8> f = readAll(kGlobalExcludeFile);
    std::vector<std::string> out;
    std::string cur;
    for (u8 c : f) {
        if (c == '\n') { out.push_back(cur); cur.clear(); }
        else if (c != '\r') cur.push_back((char)c);
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

/// The title a line leaves out, 0 for none. kaiHEN ignores the last three digits.
u64 lineExcludes(const std::string& s) {
    if (s.size() < 17 || (s[0] != 'X' && s[0] != 'x')) return 0;
    u64 id = 0;
    for (int i = 1; i <= 16; i++) {
        const char c = (char)std::tolower((unsigned char)s[i]);
        if (!std::isxdigit((unsigned char)c)) return 0;
        id = (id << 4) | (u64)(c <= '9' ? c - '0' : c - 'a' + 10);
    }
    return id & ~0xfffull;
}

void scanExcluded() {
    g_excluded.clear();
    for (const auto& l : excludeLines())
        if (const u64 id = lineExcludes(l)) g_excluded.push_back(id);
}

bool isExcluded(u64 appId) {
    return std::find(g_excluded.begin(), g_excluded.end(), appId & ~0xfffull) != g_excluded.end();
}

/// Adds or removes the game's line; the others stay. The file goes when nothing is left.
bool setExcluded(const Game& g, bool excl) {
    std::string blob;
    for (const auto& l : excludeLines())
        if (!l.empty() && lineExcludes(l) != (g.appId & ~0xfffull)) blob += l + "\n";
    if (excl) {
        char id[20];
        std::snprintf(id, sizeof(id), "X%016lx", g.appId & ~0xfffull);
        blob += std::string(id) + " " + g.name + "\n";
    }
    mkdir(kGlobalDir, 0777);
    const bool ok = !blob.empty() ? writeText(kGlobalExcludeFile, blob)
                                  : remove(kGlobalExcludeFile) == 0 || !exists(kGlobalExcludeFile);
    scanExcluded();
    return ok;
}

/// Minus on a selected game while global is on: take this one game out of the global module
/// (or put it back). Takes effect the next time that game starts, no reboot needed.
void perGameGlobalMenu(Game& g) {
    const bool off = isExcluded(g.appId);
    const int c = choose(g.name,
                         {off ? L("Dieses Spiel ist vom globalen Modul ausgenommen.",
                                  "This game is excluded from the global module.")
                              : L("Dieses Spiel bekommt das globale Modul.",
                                  "This game gets the global module."),
                          L("Greift beim nächsten Start dieses Spiels (kein Neustart der Konsole nötig).",
                            "Takes effect next time this game starts (no console reboot needed).")},
                         {off ? L("Global wieder hinzufügen", "Add global back")
                              : L("Global für dieses Spiel entfernen", "Remove global for this game"),
                          L("Abbrechen", "Cancel")},
                         [] { draw(); });
    if (c != 0) return;
    const bool ok = setExcluded(g, !off);
    toast(!ok ? L("Konnte die Ausnahme-Liste nicht schreiben (SD-Karte?)",
                  "Could not write the exclude list (SD card?)")
              : off ? g.name + L(": global wieder dabei", ": global added back")
                    : g.name + L(": global entfernt (beim nächsten Start)", ": global removed (from next start)"));
}

/// The Minus button: the module for all games at once
void modeMenu(Game* sel) {
    int own = perGameLeft(), listed = 0;
    for (auto& g : g_games) listed += g.amiibo >= 0 || g.ourSlot >= 0;
    const std::string now = std::string(L("Jetzt: Global ", "Now: global ")) + (g_global == St::Off ? L("aus", "off") : L("an", "on")) +
                            L(", eigene Module in ", ", own modules in ") + std::to_string(own) + L(" Spielen.", " games.");

    // With global on and a game selected, offer the per-game opt-out first.
    const bool perGame = sel && g_global != St::Off;
    std::vector<std::string> opts;
    if (perGame)
        opts.push_back(isExcluded(sel->appId)
                           ? sel->name + L(": Global wieder hinzufügen", ": add global back")
                           : sel->name + L(": Global für dieses Spiel entfernen", ": remove global for this game"));
    const int base = (int)opts.size();
    opts.push_back(L("Alle auf Global (ein Modul, experimentell)", "All to global (one module, experimental)"));
    opts.push_back(L("Alle auf Pro Spiel (subsdk in ", "All to per game (subsdk in ") + std::to_string(listed) + L(" Spielen)", " games)"));
    opts.push_back(L("Alles entfernen (Standard, ohne Amiibo)", "Remove all (default, no amiibo)"));
    opts.push_back(L("Abbrechen", "Cancel"));

    const int c = choose(L("Modul für alle Spiele einstellen", "Set the module for all games"),
                         {now, L("Vorher alle Spiele beenden. Andere Mods bleiben unberührt.", "Close all games first. Other mods are left alone.")},
                         opts, [] { draw(); });
    if (perGame && c == 0) perGameGlobalMenu(*sel);
    else if (c == base + 0) allGlobal();
    else if (c == base + 1) allPerGame();
    else if (c == base + 2) allOff();
}

void updateAll() {
    int n = 0, failed = 0;
    if (g_global == St::Update) {
        if (kaihenHasGlobal() && writeGlobal()) {
            n++;
            pluginAction(HenPluginAction_Restart);   // else it runs after a restart
        } else failed++;
        scanGlobal();
    }
    for (auto& g : g_games)
        if (g_global == St::Off && g.st == St::Update) {   // global on: leftovers are taken out (Minus), not updated
            if (install(g, g.ourSlot, false).empty()) n++;
            else failed++;
            scan(g);
        }
    toast(n || failed ? std::to_string(n) + L(" aktualisiert", " updated") + (failed ? ", " + std::to_string(failed) + L(" fehlgeschlagen", " failed") : "")
                          : L("Alles aktuell", "Everything up to date"));
}


}  // namespace app::games
