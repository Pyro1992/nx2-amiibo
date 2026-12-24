#include <cstdarg>
// NX2 Amiibo: places a virtual amiibo (emuiibo format, sdmc:/emuiibo/amiibo/<name>/amiibo.json)
// on the NFC reader of the running game. The game needs NX2 Amiibo's module
// (sdmc:/kaihen/contents/<game>/exefs/subsdk9) and kaiHEN's [modules] attach = 1: the overlay
// finds the module's block in the game through kaiHEN's ro:dmnt and writes the figure into it.
//
// The game process handle is only held while the overlay is open (onHide drops it): a handle
// kept to a game that then closes keeps its process from going away.

#define TESLA_INIT_IMPL
#include <ultra.hpp>
#include <tesla.hpp>
#include "../lib/shared/overlay_shot.hpp"
#include <kaihen.h>

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "nx2amiibo_block.h"
#include "amiibo_compat.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO_WRITE
#include "stb_image.h"

namespace {

// Language: the app's setting (sdmc:/config/nx2-amiibo/settings.ini language=0 console / 1 de / 2 en),
// else the console's: German when it is German, else English.
bool g_de = true;
const char* L(const char* de, const char* en) { return g_de ? de : en; }
void initLanguage() {
    int setting = 0;
    if (FILE* f = fopen("sdmc:/config/nx2-amiibo/settings.ini", "r")) {
        char line[64];
        while (fgets(line, sizeof(line), f))
            if (!strncmp(line, "language=", 9)) setting = atoi(line + 9);
        fclose(f);
    }
    if (setting == 1 || setting == 2) {
        g_de = setting == 1;
        return;
    }
    if (R_SUCCEEDED(setInitialize())) {
        u64 code = 0;
        SetLanguage lang;
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &lang))) g_de = lang == SetLanguage_DE;
        setExit();
    }
}

constexpr const char* kDir = "sdmc:/emuiibo/amiibo";
// the owner's Mii (nn::mii::CharInfo, 0x58 bytes), copied by the app from a registered real figure
constexpr const char* kOwnerMii = "sdmc:/config/nx2-amiibo/owner-mii.bin";
std::string g_placedFolder;   // the full folder of the amiibo placed last (the block holds 47 bytes of it)

// ---------------------------------------------------------------- amiibo files

struct Amiibo {
    std::string folder;      // relative to kDir: "<name>" or "<series>/<name>_<id>" (AmiiboGenerator)
    std::string group;       // the series folder, empty for top-level ones
    std::string name;
    Nx2AmiiboBlock fill{};   // model, uid, dates, counter, name
};

std::string readFile(const std::string& path) {
    std::string s;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        char buf[1024];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
        std::fclose(f);
    }
    return s;
}

/// The number after "key": in json at or after from; -1 when missing
long jsonNum(const std::string& j, const char* key, size_t from = 0) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k, from);
    if (p == std::string::npos) return -1;
    p = j.find(':', p + k.size());
    if (p == std::string::npos) return -1;
    return std::strtol(j.c_str() + p + 1, nullptr, 10);
}

std::string jsonStr(const std::string& j, const char* key) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k);
    if (p == std::string::npos) return {};
    p = j.find('"', j.find(':', p + k.size()));
    if (p == std::string::npos) return {};
    const size_t e = j.find('"', p + 1);
    return e == std::string::npos ? std::string{} : j.substr(p + 1, e - p - 1);
}

bool loadAmiibo(const std::string& folder, Amiibo& a) {
    const std::string j = readFile(std::string(kDir) + "/" + folder + "/amiibo.json");
    if (j.empty()) return false;
    const size_t idp = j.find("\"id\"");
    if (idp == std::string::npos) return false;
    const long gcid = jsonNum(j, "game_character_id", idp), var = jsonNum(j, "character_variant", idp),
               type = jsonNum(j, "figure_type", idp), num = jsonNum(j, "model_number", idp),
               series = jsonNum(j, "series", idp);
    if (gcid < 0 || var < 0 || type < 0 || num < 0 || series < 0) return false;
    a.folder = folder;
    {
        const std::string jn = jsonStr(j, "name");
        const size_t slash = folder.rfind('/');
        a.name = !jn.empty() ? jn : (slash == std::string::npos ? folder : folder.substr(slash + 1));
        a.group = slash == std::string::npos ? std::string() : folder.substr(0, slash);
    }
    Nx2AmiiboBlock& b = a.fill;
    // nn::nfp::ModelInfo as emuiibo makes it: character id (u16 + variant), series, number, type
    b.model[0] = gcid & 0xff;
    b.model[1] = (gcid >> 8) & 0xff;
    // Format 3 (Kirby Air Riders' larger figures, model id ending in 03): our writer stores "nx2_format": 3;
    // other tools don't, but all figures of that series (0x1E) are format 3. A real scan reports the
    // variant + 0x20 for them (found by kaiibo), and without it the game won't let the figure race.
    const long fmt = jsonNum(j, "nx2_format");
    b.format = (fmt == 3 || (fmt < 0 && series == 0x1E)) ? 3 : 2;
    b.model[2] = (var & 0xff) | (b.format == 3 ? 0x20 : 0);
    b.model[3] = series & 0xff;
    b.model[4] = num & 0xff;
    b.model[5] = (num >> 8) & 0xff;
    b.model[6] = type & 0xff;
    // uuid: [a,b,c,...]
    const size_t up = j.find("\"uuid\"");
    if (up != std::string::npos) {
        size_t p = j.find('[', up);
        const size_t e = j.find(']', up);
        int n = 0;
        while (p != std::string::npos && p < e && n < 10) {
            b.uid[n++] = static_cast<u8>(std::strtol(j.c_str() + p + 1, nullptr, 10));
            p = j.find(',', p + 1);
        }
        b.uid_len = 7;
    }
    if (jsonStr(j, "use_random_uuid") == "" && j.find("\"use_random_uuid\": true") != std::string::npos) {
        for (int i = 1; i < 7; i++) b.uid[i] = static_cast<u8>(std::rand());
    }
    const size_t lw = j.find("\"last_write_date\"");
    if (lw != std::string::npos) {
        b.year = static_cast<u16>(std::max(0L, jsonNum(j, "y", lw)));
        b.month = static_cast<u8>(std::max(0L, jsonNum(j, "m", lw)));
        b.day = static_cast<u8>(std::max(0L, jsonNum(j, "d", lw)));
    }
    b.write_counter = static_cast<u16>(std::max(0L, jsonNum(j, "write_counter")));
    b.version_byte = static_cast<u8>(std::max(0L, jsonNum(j, "version")));
    std::snprintf(b.name, sizeof(b.name), "%s", folder.c_str());

    const std::string dir = std::string(kDir) + "/" + folder;
    // owner: only a figure with a Mii counts as registered
    const std::string mii = readFile(dir + "/" + (jsonStr(j, "mii_charinfo_file").empty() ? std::string("mii-charinfo.bin")
                                                                                        : jsonStr(j, "mii_charinfo_file")));
    // no Mii of its own: the owner the app copied from a registered real figure (Scan tab), so games that
    // need an owner (Kirby Air Riders) accept the figure; the nickname is then the figure's name, cut to
    // the 10 characters a real amiibo nickname has
    const std::string own = mii.size() == sizeof(b.mii) ? std::string() : readFile(kOwnerMii);
    if (mii.size() == sizeof(b.mii) || own.size() == sizeof(b.mii)) {
        std::memcpy(b.mii, (mii.size() == sizeof(b.mii) ? mii : own).data(), sizeof(b.mii));
        b.has_mii = 1;
        if (mii.size() == sizeof(b.mii)) {
            std::snprintf(b.nickname, 41, "%s", jsonStr(j, "name").c_str());
        } else {
            const std::string n = jsonStr(j, "name");
            size_t cut = 0;
            for (int chars = 0; cut < n.size() && chars < 10; chars++) {
                cut++;
                while (cut < n.size() && (static_cast<u8>(n[cut]) & 0xC0) == 0x80) cut++;
            }
            std::snprintf(b.nickname, 41, "%s", n.substr(0, std::min<size_t>(cut, 40)).c_str());
        }
        const size_t fw = j.find("\"first_write_date\"");
        if (fw != std::string::npos) {
            b.reg_year = static_cast<u16>(std::max(0L, jsonNum(j, "y", fw)));
            b.reg_month = static_cast<u8>(std::max(0L, jsonNum(j, "m", fw)));
            b.reg_day = static_cast<u8>(std::max(0L, jsonNum(j, "d", fw)));
        }
    }
    // format 3: the extended area, kept next to the areas
    if (b.format == 3) {
        const std::string ext = readFile(dir + "/extended.bin");
        if (!ext.empty()) {
            std::memcpy(b.extended, ext.data(), std::min(ext.size(), sizeof(b.extended)));
            b.ext_exists = 1;
        }
    }
    // the game's save data: areas.json names the current one, areas/0x<id>.bin holds it
    const std::string areas = readFile(dir + "/areas.json");
    const long cur = areas.empty() ? 0 : jsonNum(areas, "current_area_access_id");
    if (cur > 0) {
        char f[64];
        std::snprintf(f, sizeof(f), "/areas/0x%08X.bin", static_cast<u32>(cur));
        const std::string data = readFile(dir + f);
        if (!data.empty()) {
            b.area_exists = 1;
            b.area_access_id = static_cast<u32>(cur);
            std::memcpy(b.area, data.data(), std::min(data.size(), sizeof(b.area)));
        }
    }
    return true;
}

/// Saves the game's save data of the figure on the reader to its folder, emuiibo's layout
bool saveArea(const Nx2AmiiboBlock& b, u64 programId) {
    if (!b.area_exists || !b.name[0]) return false;
    const std::string rel = g_placedFolder.compare(0, std::strlen(b.name), b.name) == 0 ? g_placedFolder : std::string(b.name);
    const std::string dir = std::string(kDir) + "/" + rel;
    if (b.format == 3 && b.ext_exists) {
        if (FILE* e = std::fopen((dir + "/extended.bin").c_str(), "wb")) {
            std::fwrite(b.extended, 1, sizeof(b.extended), e);
            std::fclose(e);
        }
    }
    mkdir((dir + "/areas").c_str(), 0777);
    char f[64];
    std::snprintf(f, sizeof(f), "/areas/0x%08X.bin", b.area_access_id);
    FILE* out = std::fopen((dir + f).c_str(), "wb");
    if (!out) return false;
    const bool ok = std::fwrite(b.area, 1, sizeof(b.area), out) == sizeof(b.area);
    std::fclose(out);
    if (!ok) return false;
    // areas.json: keep the other games' entries, put this one in
    std::string j = readFile(dir + "/areas.json");
    std::string entries;
    size_t p = j.find('[');
    const size_t e = j.find(']');
    if (p != std::string::npos && e != std::string::npos && e > p) {
        size_t q = p;
        while ((q = j.find('{', q + 1)) != std::string::npos && q < e) {
            const size_t qe = j.find('}', q);
            const std::string one = j.substr(q, qe - q + 1);
            if (jsonNum(one, "access_id") != static_cast<long>(b.area_access_id)) entries += one + ",";
            q = qe;
        }
    }
    char mine[128];
    std::snprintf(mine, sizeof(mine), "{\"program_id\":%llu,\"access_id\":%u}",
                  static_cast<unsigned long long>(programId ? programId : 0x0100069000078000ULL), b.area_access_id);
    char tail[64];
    std::snprintf(tail, sizeof(tail), "],\"current_area_access_id\":%u}\n", b.area_access_id);
    const std::string all = "{\"areas\":[" + entries + mine + tail;
    FILE* js = std::fopen((dir + "/areas.json").c_str(), "wb");
    if (!js) return false;
    std::fwrite(all.data(), 1, all.size(), js);
    std::fclose(js);
    return true;
}

// ---------------------------------------------------------------- the game's module

struct Link {
    Service ro{};
    bool roOpen = false;
    Handle proc = INVALID_HANDLE;
    u64 pid = 0;
    u64 block = 0;
} g_link;

void dropGame() {
    if (g_link.proc != INVALID_HANDLE) svcCloseHandle(g_link.proc);
    g_link.proc = INVALID_HANDLE;
    g_link.block = 0;
    g_link.pid = 0;
}

void closeLink() {
    dropGame();
    if (g_link.roOpen) serviceClose(&g_link.ro);
    g_link.roOpen = false;
}

/// The block: first in a read-write code region (the module's data), heap/alias/stack skipped
u64 findBlock(Handle proc) {
    struct { u64 start, end; } skip[3] = {};
    const u32 kinds[3][2] = {{InfoType_HeapRegionAddress, InfoType_HeapRegionSize},
                             {InfoType_AliasRegionAddress, InfoType_AliasRegionSize},
                             {InfoType_StackRegionAddress, InfoType_StackRegionSize}};
    for (int i = 0; i < 3; i++) {
        u64 a = 0, sz = 0;
        if (R_SUCCEEDED(svcGetInfo(&a, kinds[i][0], proc, 0)) && R_SUCCEEDED(svcGetInfo(&sz, kinds[i][1], proc, 0)))
            skip[i] = {a, a + sz};
    }
    // on the heap, page aligned: RO cannot map every buffer in the overlay's .bss for IPC
    static u8* buf = static_cast<u8*>(std::aligned_alloc(0x1000, 0x1000));
    if (!buf) return 0;
    u64 addr = 0;
    for (int guard = 0; guard < 4096; guard++) {
        bool jumped = false;
        for (const auto& r : skip)
            if (r.end > r.start && addr >= r.start && addr < r.end) {
                addr = r.end;
                jumped = true;
            }
        if (jumped && addr == 0) break;
        MemoryInfo mi{};
        if (R_FAILED(kaihenQueryApplicationMemory(&g_link.ro, proc, addr, &mi))) break;
        if (mi.type == MemType_CodeMutable && (mi.perm & Perm_R) && mi.size >= 0x400 &&
            R_SUCCEEDED(kaihenReadApplicationMemory(&g_link.ro, proc, mi.addr, buf, 0x400))) {
            for (size_t off = 0; off + 8 <= 0x400; off += 16)
                if (std::memcmp(buf + off, NX2AMIIBO_MAGIC, 8) == 0) return mi.addr + off;
        }
        const u64 next = mi.addr + mi.size;
        if (next <= addr || next == 0) break;
        addr = next;
    }
    return 0;
}

enum class Conn { NoGame, NoAccess, NoModule, Ok };

Conn connect() {
    u64 pid = 0;
    if (R_FAILED(pmdmntGetApplicationProcessId(&pid)) || pid == 0) {
        dropGame();
        return Conn::NoGame;
    }
    if (pid != g_link.pid) {
        dropGame();
        g_link.pid = pid;
    }
    if (g_link.block) return Conn::Ok;
    if (!g_link.roOpen) {
        if (R_FAILED(kaihenOpenProcessMemoryService(&g_link.ro))) return Conn::NoAccess;
        g_link.roOpen = true;
    }
    if (g_link.proc == INVALID_HANDLE && R_FAILED(kaihenGetApplicationProcess(&g_link.ro, pid, &g_link.proc))) {
        g_link.proc = INVALID_HANDLE;
        return Conn::NoAccess;
    }
    g_link.block = findBlock(g_link.proc);
    return g_link.block ? Conn::Ok : Conn::NoModule;
}

Nx2AmiiboBlock* scratch() {
    static auto* b = static_cast<Nx2AmiiboBlock*>(std::aligned_alloc(0x1000, 0x1000));
    return b;
}

bool readBlock(Nx2AmiiboBlock& out) {
    Nx2AmiiboBlock* b = scratch();
    if (!b || R_FAILED(kaihenReadApplicationMemory(&g_link.ro, g_link.proc, g_link.block, b, sizeof(*b)))) {
        dropGame();
        return false;
    }
    if (std::memcmp(b->magic, NX2AMIIBO_MAGIC, 8) != 0) {
        dropGame();
        return false;
    }
    out = *b;
    return true;
}

template <typename T>
bool writeField(size_t off, const T* src, size_t size) {
    u8* b = reinterpret_cast<u8*>(scratch());
    if (!b) return false;
    std::memcpy(b, src, size);
    return R_SUCCEEDED(kaihenWriteApplicationMemory(&g_link.ro, g_link.proc, g_link.block + off, b, size));
}

/// Writes the figure, then bumps place_seq: the module takes it from there
bool place(const Amiibo& a) {
    if (connect() != Conn::Ok) return false;
    Nx2AmiiboBlock cur;
    if (!readBlock(cur)) return false;
    Nx2AmiiboBlock fill = a.fill;
    fill.area_dirty_seq = fill.area_saved_seq = cur.area_dirty_seq;   // nothing to save yet
    const u8* src = reinterpret_cast<const u8*>(&fill);
    // the figure, and its owner and save data; the module's diagnostics between them stay
    const size_t a1 = offsetof(Nx2AmiiboBlock, model), e1 = offsetof(Nx2AmiiboBlock, defs_found);
    const size_t a2 = offsetof(Nx2AmiiboBlock, has_mii), e2 = sizeof(Nx2AmiiboBlock);
    if (!writeField(a1, src + a1, e1 - a1) || !writeField(a2, src + a2, e2 - a2)) return false;
    const u32 seq = cur.place_seq + 1;
    return writeField(offsetof(Nx2AmiiboBlock, place_seq), &seq, sizeof(seq));
}

bool removeTag() {
    if (connect() != Conn::Ok) return false;
    Nx2AmiiboBlock cur;
    if (!readBlock(cur)) return false;
    const u32 seq = cur.remove_seq + 1;
    return writeField(offsetof(Nx2AmiiboBlock, remove_seq), &seq, sizeof(seq));
}

/// The module's "leave it placed" switch as it is now (off without a game)
bool keepNow() {
    if (connect() != Conn::Ok) return false;
    Nx2AmiiboBlock cur;
    return readBlock(cur) && cur.keep != 0;
}

bool setKeep(bool on) {
    if (connect() != Conn::Ok) return false;
    const u32 v = on ? 1 : 0;
    return writeField(offsetof(Nx2AmiiboBlock, keep), &v, sizeof(v));
}

std::string statusText(Conn c, const Nx2AmiiboBlock* b) {
    switch (c) {
        case Conn::NoGame: return L("Kein Spiel offen", "No game open");
        case Conn::NoAccess: return L("Kein Zugriff (attach = 1?)", "No access (attach = 1?)");
        case Conn::NoModule: return L("Spiel ohne Amiibo-Modul", "Game without the amiibo module");
        default: break;
    }
    if (b->fail_step == NX2AMIIBO_FAIL_NO_NFP_USE) return L("Dieses Spiel liest keine Amiibo", "This game reads no amiibo");
    if (b->fail_step == NX2AMIIBO_FAIL_SDK_PATCH) return L("Umleiten ging nicht", "Redirect failed");
    if (!(b->status & NX2AMIIBO_HOOKED)) return L("Modul da, nfp nicht gefunden", "Module there, nfp not found");
    if (b->status & NX2AMIIBO_MOUNTED) return L("Spiel liest Amiibo...", "Game is reading the amiibo...");
    if (b->status & NX2AMIIBO_TAG_ON)
        return (b->status & NX2AMIIBO_DETECTING) ? L("Amiibo liegt auf", "Amiibo is placed") : L("Liegt bereit (Spiel sucht noch nicht)", "Ready (game is not looking yet)");
    if (b->status & NX2AMIIBO_DETECTING) return L("Spiel wartet auf Amiibo", "Game is waiting for an amiibo");
    return L("Bereit", "Ready");
}

void notify(const std::string& text) {
    if (tsl::notification) tsl::notification->showNow(text, 22);
}

std::string g_lastPlaced;

/// The module's diagnostics as text in sdmc:/config/nx2-amiibo/diag.txt, when they change
void writeDiag(const Nx2AmiiboBlock& b) {
    static std::string last;
    std::string t;
    char l[160];
    u64 tid = 0;
    pmdmntGetProgramId(&tid, g_link.pid);
    std::snprintf(l, sizeof(l), "game %016lX status %02X hooked %u fail %u modules %u served %u\n", tid, b.status,
                  b.hooked_slots, b.fail_step, b.modules, b.served);
    t += l;
    std::snprintf(l, sizeof(l), "defs %06X imports %06X os %02X state %u\n", b.defs_found, b.imports_seen, b.os_found,
                  b.game_state);
    t += l;
    if (b.fail_step == NX2AMIIBO_FAIL_SDK_PATCH) {
        std::snprintf(l, sizeof(l), "write %lX\n", static_cast<u64>(b.cand[11].base));
        t += l;
    }
    for (int i = 0; i < 3; i++) {
        std::snprintf(l, sizeof(l), "skip%d %010lX-%010lX\n", i, b.skip[i][0], b.skip[i][1]);
        t += l;
    }
    for (u32 i = 0; i < b.cand_used && i < 12; i++) {
        const auto& c = b.cand[i];
        std::snprintf(l, sizeof(l), "cand%u base %010lX size %uK result %u nsym %u tables %u\n", i, c.base, c.size_kb,
                      c.result, c.nsym, c.tables);
        t += l;
    }
    t += "calls";
    for (int i = 0; i < NX2C_Count; i++) {
        std::snprintf(l, sizeof(l), " %u", b.calls[i]);
        t += l;
    }
    t += "\n";
    if (t == last) return;
    last = t;
    mkdir("sdmc:/config", 0777);
    mkdir("sdmc:/config/nx2-amiibo", 0777);
    if (FILE* f = std::fopen("sdmc:/config/nx2-amiibo/diag.txt", "w")) {
        std::fwrite(t.data(), 1, t.size(), f);
        std::fclose(f);
    }
}

struct Folder {
    std::string rel;     // series folder, "" = the amiibo directly in kDir
    std::string label;
    int count = 0;
};

bool hasJson(const std::string& dir) {
    struct stat st;
    return stat((dir + "/amiibo.json").c_str(), &st) == 0;
}

/// The folders of kDir: one per series folder, plus "Eigene" for the amiibo lying directly in it.
/// Only directory names are read here, no amiibo.json: fast with hundreds of amiibo.
std::vector<Folder> listFolders();

/// Set each time the overlay is shown: the main page then checks whether the folders changed
/// (amiibo created, scanned or downloaded in the app while the overlay was hidden).
bool g_recheck = false;

/// Folder names and counts in one string, to see whether the list on the main page is stale
std::string folderSig(const std::vector<Folder>& v) {
    std::string sig;
    for (const auto& f : v) sig += f.rel + '\x1f' + std::to_string(f.count) + '\x1e';
    return sig;
}

std::vector<Folder> listFolders() {
    std::vector<Folder> v;
    Folder own{"", L("Eigene (eingescannt)", "Own (scanned)"), 0};
    if (DIR* d = opendir(kDir)) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            const std::string dir = std::string(kDir) + "/" + e->d_name;
            if (hasJson(dir)) {
                own.count++;
                continue;
            }
            Folder f{e->d_name, e->d_name, 0};
            if (DIR* d2 = opendir(dir.c_str())) {
                while (dirent* e2 = readdir(d2))
                    if (e2->d_name[0] != '.') f.count++;
                closedir(d2);
            }
            if (f.count) v.push_back(f);
        }
        closedir(d);
    }
    std::sort(v.begin(), v.end(), [](const Folder& x, const Folder& y) { return strcasecmp(x.label.c_str(), y.label.c_str()) < 0; });
    if (own.count) v.insert(v.begin(), own);
    return v;
}

/// The amiibo of one folder
std::vector<Amiibo> listIn(const std::string& rel) {
    std::vector<Amiibo> v;
    const std::string dir = rel.empty() ? std::string(kDir) : std::string(kDir) + "/" + rel;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            Amiibo a;
            if (loadAmiibo(rel.empty() ? std::string(e->d_name) : rel + "/" + e->d_name, a)) v.push_back(a);
        }
        closedir(d);
    }
    std::sort(v.begin(), v.end(), [](const Amiibo& x, const Amiibo& y) { return strcasecmp(x.name.c_str(), y.name.c_str()) < 0; });
    return v;
}

// ---------------------------------------------------------------- the running game's amiibo

/// The running game's id; 0 without one
u64 runningGame() {
    u64 pid = 0, tid = 0;
    if (R_FAILED(pmdmntGetApplicationProcessId(&pid)) || !pid || R_FAILED(pmdmntGetProgramId(&tid, pid))) return 0;
    return tid;
}

struct GameFigure { u64 id; std::string name; };

/// The lists the app downloaded (Settings: update the amiibo database); see kCompatFile in the app
constexpr const char* kCompatFile = "sdmc:/config/nx2-amiibo/amiibo_games.tsv";

/// The amiibo the game reads, by id; empty when neither the downloaded nor the built-in list has the game
std::vector<GameFigure> compatOf(u64 tid) {
    std::vector<GameFigure> v;
    const u64 key = tid & 0x00FFFFFFFFFFF000ull;
    if (!key) return v;
    const std::string t = readFile(kCompatFile);
    char g[32];
    std::snprintf(g, sizeof(g), "G\t%016lx\t", key);
    if (const size_t p = t.find(g); p != std::string::npos) {
        const size_t e = std::min(t.find('\n', p), t.size());
        for (size_t q = p + 19; q + 16 <= e; q += 17) v.push_back({std::strtoull(t.substr(q, 16).c_str(), nullptr, 16), {}});
        std::sort(v.begin(), v.end(), [](const GameFigure& x, const GameFigure& y) { return x.id < y.id; });
        for (GameFigure& f : v) {
            char n[32];
            std::snprintf(n, sizeof(n), "\nF\t%016lx\t", f.id);
            if (const size_t a = t.find(n, e - 1); a != std::string::npos) f.name = t.substr(a + 20, t.find('\n', a + 20) - a - 20);
        }
        return v;
    }
    for (const CompatGame& c : kCompatGames)
        if (c.id == key)
            for (int i = 0; i < c.count; i++) {
                const CompatFigure& f = kCompatFigures[kCompatIndex[c.first + i]];
                v.push_back({f.id, f.name});
            }
    return v;
}

/// The figure's index in v (sorted by id) or -1. The id's last byte is the format (02 / 03): not compared.
int figureIndex(const std::vector<GameFigure>& figures, u64 id) {
    int lo = 0, hi = static_cast<int>(figures.size()) - 1;
    while (lo <= hi) {
        const int m = (lo + hi) / 2;
        const u64 v = figures[m].id >> 8;
        if (v == id >> 8) return m;
        if (v < id >> 8) lo = m + 1;
        else hi = m - 1;
    }
    return -1;
}

/// The id at the end of a folder our app made ("<name>_<16 digits>"); 0 without one
u64 idInName(const std::string& n) {
    if (n.size() < 17 || n[n.size() - 17] != '_') return 0;
    const std::string h = n.substr(n.size() - 16);
    if (h.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return 0;
    return std::strtoull(h.c_str(), nullptr, 16);
}

u64 idOf(const Amiibo& a) {
    const u8* m = a.fill.model;
    const u8 variant = a.fill.format == 3 ? m[2] & ~0x20 : m[2];   // loadAmiibo added 0x20
    return (u64)m[0] << 56 | (u64)m[1] << 48 | (u64)variant << 40 | (u64)m[6] << 32 | (u64)m[5] << 24 |
           (u64)m[4] << 16 | (u64)m[3] << 8 | a.fill.format;
}

struct ForGame {
    std::vector<Amiibo> have;
    std::vector<std::string> missing;
};

/// The figures of game on the SD card, and the names of those that are not there. Only the folders that
/// can match are read: the app's folders carry the id in their name.
ForGame figuresFor(const std::vector<GameFigure>& game) {
    ForGame r;
    std::vector<bool> got(game.size(), false);
    auto look = [&](const std::string& rel, const std::string& name) {
        const u64 named = idInName(name);
        if (named && figureIndex(game, named) < 0) return;
        Amiibo a;
        if (!loadAmiibo(rel, a)) return;
        const int i = figureIndex(game, idOf(a));
        if (i < 0) return;
        got[i] = true;
        r.have.push_back(std::move(a));
    };
    if (DIR* d = opendir(kDir)) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            const std::string name = e->d_name, dir = std::string(kDir) + "/" + name;
            if (hasJson(dir)) {
                look(name, name);
                continue;
            }
            if (DIR* d2 = opendir(dir.c_str())) {
                while (dirent* e2 = readdir(d2))
                    if (e2->d_name[0] != '.') look(name + "/" + e2->d_name, e2->d_name);
                closedir(d2);
            }
        }
        closedir(d);
    }
    std::sort(r.have.begin(), r.have.end(), [](const Amiibo& x, const Amiibo& y) { return strcasecmp(x.name.c_str(), y.name.c_str()) < 0; });
    for (size_t i = 0; i < game.size(); i++)
        if (!got[i]) r.missing.push_back(game[i].name);
    std::sort(r.missing.begin(), r.missing.end());
    return r;
}

Amiibo g_last;
bool g_haveLast = false;

void placeAndTell(const Amiibo& a) {
    if (place(a)) {
        g_lastPlaced = a.name;
        g_placedFolder = a.folder;
        g_last = a;
        g_haveLast = true;
        notify(a.name + L(" aufgelegt", " placed"));
    } else {
        notify(L("Kein Spiel mit Amiibo-Modul", "No game with the amiibo module"));
    }
}

// ---------------------------------------------------------------- icons

constexpr int kIcon = 40;

/// The picture of an amiibo: amiibo.png in its folder (AmiiboGenerator with pictures on), else
/// the generator's picture cache by id
std::string pictureOf(const Amiibo& a) {
    std::string p = std::string(kDir) + "/" + a.folder + "/amiibo.png";
    struct stat st;
    if (stat(p.c_str(), &st) == 0) return p;
    const u8* m = a.fill.model;
    char id[24];
    std::snprintf(id, sizeof(id), "%02x%02x%02x%02x%02x%02x%02x02", m[0], m[1], m[2], m[6], m[5], m[4], m[3]);
    p = std::string("sdmc:/emuiibo/.images/") + id + ".png";
    return stat(p.c_str(), &st) == 0 ? p : std::string();
}

/// A list item with the amiibo's picture at its right end, loaded when it is first drawn
class AmiiboItem : public tsl::elm::ListItem {
    std::string m_pic;
    std::vector<u8> m_px;     // kIcon x kIcon RGBA8888
    bool m_tried = false;

public:
    static inline u64 s_frameTick = 0;
    static inline int s_budget = 0;

    AmiiboItem(const Amiibo& a) : ListItem(a.name), m_pic(pictureOf(a)) {
    }

protected:
    // Room for the picture at the right end: a long name is cut ("...") before it, and when the
    // row is selected it scrolls only up to it (the scroll area ends where the value slot starts).
    // Picture: 19 px margin + kIcon; the rest is the gap plus ListItem's 20 px truncation slack.
    s32 valueReservedWidth(tsl::gfx::Renderer* r) override {
        return m_pic.empty() ? ListItem::valueReservedWidth(r) : 19 + kIcon + 50;
    }
    bool switch2ExtendsRight() override { return m_pic.empty(); }

public:

    void draw(tsl::gfx::Renderer* r) override {
        ListItem::draw(r);
        if (!m_tried && !m_pic.empty()) {
            const u64 now = armGetSystemTick();
            if (now != s_frameTick && now - s_frameTick > armGetSystemTickFreq() / 100) {
                s_frameTick = now;
                s_budget = 1;   // one picture per frame
            }
            if (s_budget > 0) {
                s_budget--;
                m_tried = true;
                load();
            }
        }
        if (!m_px.empty()) {
            const s32 x = getX() + getWidth() - 19 - kIcon, y = getY() + (getHeight() - kIcon) / 2;
            r->drawBitmap(x, y, kIcon, kIcon, m_px.data());   // logical position; scales itself on Switch 2
        }
    }

private:
    void load() {
        int w, h, ch;
        unsigned char* d = stbi_load(m_pic.c_str(), &w, &h, &ch, 4);
        if (!d) return;
        m_px.assign(kIcon * kIcon * 4, 0);
        // fit into the square, keep the aspect ratio, box filter
        const float s = std::max((float)w / kIcon, (float)h / kIcon);
        const int dw = std::max(1, (int)(w / s)), dh = std::max(1, (int)(h / s));
        const int ox = (kIcon - dw) / 2, oy = (kIcon - dh) / 2;
        for (int y = 0; y < dh; y++)
            for (int x = 0; x < dw; x++) {
                const int x0 = (int)(x * s), x1 = std::max(x0 + 1, (int)((x + 1) * s));
                const int y0 = (int)(y * s), y1 = std::max(y0 + 1, (int)((y + 1) * s));
                unsigned acc[4] = {0, 0, 0, 0}, n = 0;
                for (int yy = y0; yy < y1 && yy < h; yy++)
                    for (int xx = x0; xx < x1 && xx < w; xx++) {
                        const unsigned char* p = d + (yy * w + xx) * 4;
                        for (int c = 0; c < 4; c++) acc[c] += p[c];
                        n++;
                    }
                u8* o = &m_px[((oy + y) * kIcon + ox + x) * 4];
                for (int c = 0; c < 4; c++) o[c] = n ? (u8)(acc[c] / n) : 0;
            }
        stbi_image_free(d);
    }
};

class FolderGui : public tsl::Gui {
    std::string m_rel, m_label;

public:
    FolderGui(std::string rel, std::string label) : m_rel(std::move(rel)), m_label(std::move(label)) {}

    bool handleInput(u64 keysDown, u64 keysHeld, const HidTouchState&, HidAnalogStickState, HidAnalogStickState) override {
        return OverlayShot::check(keysDown, keysHeld);   // R3: a picture of the overlay (lib/shared/overlay_shot.hpp)
    }


    tsl::elm::Element* createUI() override {
        auto* frame = new OverlayShot::Frame(m_label, "NX2 Amiibo");
        auto* list = new tsl::elm::List();
        const std::vector<Amiibo> all = listIn(m_rel);
        list->addItem(new tsl::elm::CategoryHeader(std::to_string(all.size()) + L(" amiibo  \uE0E0 auflegen  \uE0E1 zurück", " amiibo  \uE0E0 place  \uE0E1 back")));
        for (const auto& a : all) {
            auto* item = new AmiiboItem(a);
            item->setClickListener([a](u64 keys) {
                if (!(keys & KEY_A)) return false;
                placeAndTell(a);
                return true;
            });
            list->addItem(item);
        }
        if (all.empty()) list->addItem(new tsl::elm::ListItem(L("Leer", "Empty"), "", true));
        frame->setContent(list);
        return frame;
    }
};

/// The amiibo on the SD card that the running game reads
class GameGui : public tsl::Gui {
    std::vector<GameFigure> m_game;

public:
    explicit GameGui(std::vector<GameFigure> g) : m_game(std::move(g)) {}

    bool handleInput(u64 keysDown, u64 keysHeld, const HidTouchState&, HidAnalogStickState, HidAnalogStickState) override {
        return OverlayShot::check(keysDown, keysHeld);
    }

    tsl::elm::Element* createUI() override {
        auto* frame = new OverlayShot::Frame(L("Für dieses Spiel", "For this game"), "NX2 Amiibo");
        auto* list = new tsl::elm::List();
        const ForGame f = figuresFor(m_game);
        list->addItem(new tsl::elm::CategoryHeader(std::to_string(f.have.size()) + L(" amiibo  \uE0E0 auflegen  \uE0E1 zurück", " amiibo  \uE0E0 place  \uE0E1 back")));
        for (const auto& a : f.have) {
            auto* item = new AmiiboItem(a);
            item->setClickListener([a](u64 keys) {
                if (!(keys & KEY_A)) return false;
                placeAndTell(a);
                return true;
            });
            list->addItem(item);
        }
        if (f.have.empty()) list->addItem(new tsl::elm::ListItem(L("Noch keins auf der SD-Karte", "None on the SD card yet"), "", true));
        if (!f.missing.empty()) {
            constexpr size_t kShown = 20;
            list->addItem(new tsl::elm::CategoryHeader(L("Geht auch, fehlt dir: ", "Also works, you lack: ") + std::to_string(f.missing.size())));
            for (size_t i = 0; i < f.missing.size() && i < kShown; i++)
                list->addItem(new tsl::elm::ListItem(f.missing[i], "", true));
            if (f.missing.size() > kShown)
                list->addItem(new tsl::elm::ListItem(L("und weitere: ", "and more: ") + std::to_string(f.missing.size() - kShown), "", true));
        }
        frame->setContent(list);
        return frame;
    }
};

/// Which module runs in the game, shown at the top right (empty: no game, or not readable)
std::string g_badge;
tsl::Color g_badgeColor{0xF, 0xF, 0xF, 0xF};

void setBadge(Conn c, const Nx2AmiiboBlock& b) {
    if (c == Conn::NoModule) {
        g_badge = L("Kein Modul", "No module");
        g_badgeColor = tsl::Color(0xF, 0x6, 0x6, 0xF);
    } else if (c != Conn::Ok) {
        g_badge.clear();
    } else if ((b.status & NX2AMIIBO_IS_GLOBAL) || b.fail_step == NX2AMIIBO_FAIL_NO_NFP_USE) {
        g_badge = L("Modul: Global", "Module: global");
        g_badgeColor = tsl::Color(0x5, 0xE, 0x8, 0xF);
    } else {
        g_badge = L("Modul: Pro Spiel", "Module: per game");
        g_badgeColor = tsl::Color(0x6, 0xB, 0xF, 0xF);
    }
}

/// The main page's frame: the badge on the subtitle's line, right-aligned
class BadgeFrame : public OverlayShot::Frame {
public:
    using OverlayShot::Frame::Frame;
    void draw(tsl::gfx::Renderer* r) override {
        tsl::elm::OverlayFrame::draw(r);
        if (!g_badge.empty()) {
            const s32 w = r->getTextDimensions(g_badge, false, 15).first;
            r->drawString(g_badge, false, static_cast<s32>(tsl::cfg::FramebufferWidth) - 20 - w, 75, 15, r->a(g_badgeColor));
        }
        if (OverlayShot::g_req) OverlayShot::take(r);
    }
};

class AmiiboGui : public tsl::Gui {
    std::string m_sig;   // folderSig of the folders listed below
    u64 m_game = 0;      // the game the page was built for
    tsl::elm::ListItem* m_status = nullptr;
    tsl::elm::ListItem* m_info = nullptr;
    tsl::elm::ListItem* m_last = nullptr;
    u64 m_next = 0;

public:
    bool handleInput(u64 keysDown, u64 keysHeld, const HidTouchState&, HidAnalogStickState, HidAnalogStickState) override {
        return OverlayShot::check(keysDown, keysHeld);   // R3: a picture of the overlay (lib/shared/overlay_shot.hpp)
    }

    tsl::elm::Element* createUI() override {
        auto* frame = new BadgeFrame("NX2 Amiibo", "by Pyro1992  v" APP_VERSION);
        auto* list = new tsl::elm::List();

        m_game = runningGame();
        if (std::vector<GameFigure> g = compatOf(m_game); !g.empty()) {
            list->addItem(new tsl::elm::CategoryHeader(L("Passend zum Spiel", "For the running game")));
            auto* fit = new tsl::elm::ListItem(L("Unterstützte Amiibo", "Supported amiibo"), std::to_string(g.size()));
            fit->setClickListener([g](u64 keys) {
                if (!(keys & KEY_A)) return false;
                tsl::changeTo<GameGui>(g);
                return true;
            });
            list->addItem(fit);
        }

        list->addItem(new tsl::elm::CategoryHeader(L("Spiel", "Game")));
        m_status = new tsl::elm::ListItem(L("Status", "Status"), "...");
        list->addItem(m_status);
        m_info = new tsl::elm::ListItem(L("Gelesen", "Read"), "-");
        list->addItem(m_info);

        m_last = new tsl::elm::ListItem(L("Nochmal auflegen", "Place again"), g_haveLast ? g_last.name : "-");
        m_last->setClickListener([this](u64 keys) {
            if (!(keys & KEY_A)) return false;
            if (g_haveLast) placeAndTell(g_last);
            else notify(L("Noch keins aufgelegt", "None placed yet"));
            m_next = 0;
            return true;
        });
        list->addItem(m_last);

        auto* remove = new tsl::elm::ListItem(L("Amiibo entfernen", "Remove amiibo"));
        remove->setClickListener([this](u64 keys) {
            if (!(keys & KEY_A)) return false;
            notify(removeTag() ? L("Amiibo entfernt", "Amiibo removed") : L("Kein Spiel mit Amiibo-Modul", "No game with the amiibo module"));
            m_next = 0;
            return true;
        });
        list->addItem(remove);

        auto* keep = new tsl::elm::ToggleListItem(L("Liegen lassen", "Leave it placed"), keepNow(), L("an", "on"), L("aus", "off"));
        keep->setStateChangedListener([](bool on) {
            if (!setKeep(on)) notify(L("Kein Spiel mit Amiibo-Modul", "No game with the amiibo module"));
        });
        list->addItem(keep);

        const std::vector<Folder> folders = listFolders();
        m_sig = folderSig(folders);
        list->addItem(new tsl::elm::CategoryHeader(L("Ordner  \uE0E0 öffnen", "Folders  \uE0E0 open")));
        if (folders.empty()) list->addItem(new tsl::elm::ListItem(L("Keine in sdmc:/emuiibo/amiibo", "None in sdmc:/emuiibo/amiibo"), "", true));
        for (const auto& f : folders) {
            auto* item = new tsl::elm::ListItem(f.label, std::to_string(f.count));
            item->setClickListener([f](u64 keys) {
                if (!(keys & KEY_A)) return false;
                tsl::changeTo<FolderGui>(f.rel, f.label);
                return true;
            });
            list->addItem(item);
        }
        frame->setContent(list);
        return frame;
    }

    void update() override {
        if (g_recheck) {
            g_recheck = false;
            if (folderSig(listFolders()) != m_sig) {
                tsl::swapTo<AmiiboGui>();   // the folders changed: build the page again
                return;
            }
        }
        const u64 now = armGetSystemTick();
        if (now < m_next) return;
        m_next = now + armGetSystemTickFreq();
        if (runningGame() != m_game) {
            tsl::swapTo<AmiiboGui>();   // another game, or none now: its amiibo at the top
            return;
        }
        const Conn c = connect();
        Nx2AmiiboBlock b{};
        if (c == Conn::Ok && !readBlock(b)) {
            setBadge(Conn::NoModule, b);
            m_status->setValue(L("Spiel ohne Amiibo-Modul", "Game without the amiibo module"));
            return;
        }
        setBadge(c, b);
        m_status->setValue(statusText(c, &b));
        if (m_last) m_last->setValue(g_haveLast ? g_last.name : "-");
        if (c == Conn::Ok) writeDiag(b);
        if (c == Conn::Ok && b.area_dirty_seq != b.area_saved_seq) {
            u64 tid = 0;
            pmdmntGetProgramId(&tid, g_link.pid);
            if (saveArea(b, tid)) {
                const u32 seq = b.area_dirty_seq;
                writeField(offsetof(Nx2AmiiboBlock, area_saved_seq), &seq, sizeof(seq));
                notify(std::string(L("Spieldaten gespeichert: ", "Game data saved: ")) + b.name);
            }
        }
        if (c == Conn::Ok) {
            char t[64];
            std::snprintf(t, sizeof(t), g_de ? "%u mal" : "%u times", b.served);
            m_info->setValue(t);
        } else {
            m_info->setValue("-");
        }
    }
};

class AmiiboOverlay : public tsl::Overlay {
public:
    void initServices() override {
        OverlayShot::g_name = "nx2-amiibo";
        initLanguage();
        pmdmntInitialize();
    }
    void onShow() override { g_recheck = true; }
    void onHide() override { dropGame(); }
    void exitServices() override {
        closeLink();
        pmdmntExit();
    }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<AmiiboGui>(); }
};

}  // namespace

int main(int argc, char** argv) {
    return tsl::loop<AmiiboOverlay>(argc, argv);
}
