// NX2 Amiibo: what every tab shares: colours, the renderer, files, the amiibo database, the picture cache with
// its downloader, and the widgets (header, tabs, cards, toast, dialogs).
#pragma once
#include <switch.h>
#include <curl/curl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <dirent.h>
#include <map>
#include <set>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "stb_image.h"
#include "stb_image_resize.h"
#include "stb_image_write.h"

#include "amiibo_db.h"
#include "gfx.hpp"
#include "logo.h"

namespace app {

using gfx::rgba;

/// Language: German when the console is set to German, else English; settings can force one
inline bool g_de = true;
inline bool g_allowOnline = false;   // the user allowed the internet (settings); nothing goes online before
inline bool g_fpsModule = false;     // expert setting: games that attach themselves get the module with kaiHEN's FPS counter
inline bool g_consoleDe = true;
inline int g_langSetting = 0;   // 0 console, 1 Deutsch, 2 English
inline const char* L(const char* de, const char* en) { return g_de ? de : en; }
inline void applyLanguage() { g_de = g_langSetting == 1 ? true : g_langSetting == 2 ? false : g_consoleDe; }
inline void initLanguage() {
    if (R_SUCCEEDED(setInitialize())) {
        u64 code = 0;
        SetLanguage lang;
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &lang))) g_consoleDe = lang == SetLanguage_DE;
        setExit();
    }
    applyLanguage();
}

// ---------------------------------------------------------------- look

const uint32_t cBg0 = rgba(20, 22, 33), cBg1 = rgba(11, 12, 18), cPanel = rgba(29, 32, 46), cCard = rgba(36, 40, 56),
               cCardHi = rgba(50, 56, 78), cText = rgba(238, 240, 248), cDim = rgba(145, 152, 175),
               cFaint = rgba(90, 96, 118), cGrey = rgba(66, 72, 94), cShade = rgba(0, 0, 0, 175),
               cGreen = rgba(60, 185, 110), cYellow = rgba(230, 170, 40), cRed = rgba(230, 60, 70);

// the colours of the emuiibo logo, one per tab
const uint32_t cTabColour[] = {rgba(230, 52, 64), rgba(18, 150, 110), rgba(30, 160, 230), rgba(240, 160, 20)};

const char* kA = "\uE0E0";
const char* kB = "\uE0E1";
const char* kX = "\uE0E2";
const char* kY = "\uE0E3";
const char* kL = "\uE0E4";
const char* kR = "\uE0E5";
const char* kZL = "\uE0E6";
const char* kZR = "\uE0E7";
const char* kPlus = "\uE0EF";
const char* kMinus = "\uE0F0";

inline gfx::Renderer g_r;
inline PadState g_pad;
inline int g_tab = 0;

constexpr int kContentY = 150, kContentH = 506, kFooterY = 668;

inline uint32_t mix(uint32_t a, uint32_t b, float t) {
    auto ch = [&](int s) { return (uint32_t)((((a >> s) & 0xff) * (1 - t) + ((b >> s) & 0xff) * t)) << s; };
    return ch(0) | ch(8) | ch(16) | 0xff000000u;
}
inline uint32_t alpha(uint32_t c, uint8_t a) { return (c & 0xffffff) | ((uint32_t)a << 24); }

inline u64 nowMs() { return armTicksToNs(armGetSystemTick()) / 1000000ull; }

// ---------------------------------------------------------------- files

inline bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

inline bool isDir(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

inline std::vector<u8> readAll(const std::string& p) {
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

inline std::string readText(const std::string& p) {
    const std::vector<u8> v = readAll(p);
    return std::string(v.begin(), v.end());
}

inline bool writeAll(const std::string& p, const void* d, size_t n) {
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

inline bool writeText(const std::string& p, const std::string& t) { return writeAll(p, t.data(), t.size()); }

inline std::vector<std::string> listDir(const std::string& p, bool dirs) {
    std::vector<std::string> out;
    DIR* d = opendir(p.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        const bool dir = isDir(p + "/" + e->d_name);
        if (dir == dirs) out.push_back(e->d_name);
    }
    closedir(d);
    return out;
}

/// Removes a folder with everything in it
inline bool removeTree(const std::string& p) {
    DIR* d = opendir(p.c_str());
    if (d) {
        while (dirent* e = readdir(d)) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            const std::string c = p + "/" + e->d_name;
            if (isDir(c)) removeTree(c);
            else remove(c.c_str());
        }
        closedir(d);
    }
    return rmdir(p.c_str()) == 0;
}

// ---------------------------------------------------------------- json (the few fields emuiibo files have)

inline long jsonNum(const std::string& j, const char* key, size_t from = 0) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k, from);
    if (p == std::string::npos) return -1;
    p = j.find(':', p + k.size());
    if (p == std::string::npos) return -1;
    return std::strtol(j.c_str() + p + 1, nullptr, 10);
}

inline std::string jsonStr(const std::string& j, const char* key) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k);
    if (p == std::string::npos) return {};
    p = j.find('"', j.find(':', p + k.size()));
    if (p == std::string::npos) return {};
    const size_t e = j.find('"', p + 1);
    return e == std::string::npos ? std::string{} : j.substr(p + 1, e - p - 1);
}

inline std::string jsonEsc(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o + "\"";
}

// ---------------------------------------------------------------- the amiibo database

constexpr const char* kAmiiboDir = "sdmc:/emuiibo/amiibo";
constexpr const char* kImgDir = "sdmc:/emuiibo/.images";

// The database the app uses: the built-in one (amiibo_db.h), plus what the updater saved on the SD card
// (kDbFile, from amiiboapi.org: newer figures and series, newer names), sorted by id.
constexpr const char* kDbFile = "sdmc:/config/nx2-amiibo/amiibo_db.tsv";
// Which amiibo each game reads, saved by the updater too; the overlay reads it (before its built-in list):
// "G\t<16 hex game id without its top byte>\t<16 hex figure id> <...>" and "F\t<16 hex figure id>\t<name>" lines
constexpr const char* kCompatFile = "sdmc:/config/nx2-amiibo/amiibo_games.tsv";
inline std::vector<AmiiboName> g_db;
inline std::vector<AmiiboSeries> g_dbSeries;
inline std::deque<std::string> g_dbText;   // the names read from kDbFile (g_db points into it)
inline int kDbCount = 0, kSeriesCount = 0;

/// Builds g_db / g_dbSeries; returns how many figures came from the file
inline int loadDb() {
    std::map<u64, const char*> names;
    std::map<u8, const char*> series;
    for (const AmiiboName& n : kAmiiboNames) names[n.id] = n.name;
    for (const AmiiboSeries& x : kAmiiboSeries) series[x.id] = x.name;
    g_dbText.clear();
    int fromFile = 0;
    // kDbFile: "F\t<16 hex id>\t<name>" and "S\t<2 hex series>\t<name>" lines
    if (FILE* f = std::fopen(kDbFile, "rb")) {
        char line[512];
        while (std::fgets(line, sizeof(line), f)) {
            char* nl = std::strpbrk(line, "\r\n");
            if (nl) *nl = 0;
            char* t1 = std::strchr(line, '\t');
            char* t2 = t1 ? std::strchr(t1 + 1, '\t') : nullptr;
            if (!t1 || !t2 || !t2[1]) continue;
            *t1 = *t2 = 0;
            const unsigned long long v = std::strtoull(t1 + 1, nullptr, 16);
            g_dbText.emplace_back(t2 + 1);
            if (line[0] == 'F' && line[1] == 0) {
                if (!names.count(v)) fromFile++;
                names[v] = g_dbText.back().c_str();
            } else if (line[0] == 'S' && line[1] == 0 && v < 256) {
                series[(u8)v] = g_dbText.back().c_str();
            }
        }
        std::fclose(f);
    }
    g_db.clear();
    g_dbSeries.clear();
    for (auto& [id, n] : names) g_db.push_back({id, n});
    for (auto& [id, n] : series) g_dbSeries.push_back({id, n});
    kDbCount = (int)g_db.size();
    kSeriesCount = (int)g_dbSeries.size();
    return fromFile;
}

inline u8 seriesOf(u64 id) { return (id >> 8) & 0xff; }

inline const char* seriesName(u8 id) {
    for (const AmiiboSeries& x : g_dbSeries)
        if (x.id == id) return x.name;
    return L("Unbekannte Serie", "Unknown series");
}

inline const char* dbName(u64 id) {
    for (const AmiiboName& n : g_db)
        if (n.id == id) return n.name;
    return nullptr;
}

/// The id as AmiiboAPI writes it (16 hex digits), the pictures' file name
inline std::string idString(u64 id) {
    char b[20];
    std::snprintf(b, sizeof(b), "%016llx", (unsigned long long)id);
    return b;
}

/// A file or folder name without the characters the SD card does not take
inline std::string sanitize(const std::string& in) {
    std::string s;
    for (unsigned char c : in) {
        if (c < 0x20 || std::strchr("\\/:*?\"<>|", c)) continue;
        s += (char)c;
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
    return s;
}

/// The series folder, named as AmiiboGenerator names it (both tools share the folders)
inline std::string seriesFolder(u8 series) {
    std::string out;
    for (const unsigned char* p = (const unsigned char*)seriesName(series); *p; p++) {
        if (*p >= 128 || std::strchr("!?.,'\\", *p)) continue;
        out += *p == '/' ? '_' : (char)*p;
    }
    return out;
}

/// What emuiibo's amiibo.json "id" holds, from the database id
// format: the id's last byte. 2 for almost all figures, 3 for the larger figures of Kirby Air Riders
// (series 0x1E), which games treat differently (extended save area, variant + 0x20 in ModelInfo).
struct ModelIds {
    unsigned gcid, variant, type, number, series, format = 2;
};
inline ModelIds modelOf(u64 id) {
    const u32 head = (u32)(id >> 32), tail = (u32)id;
    return {(head >> 24) | (((head >> 16) & 0xff) << 8), (head >> 8) & 0xff, head & 0xff, tail >> 16, (tail >> 8) & 0xff,
            (tail & 0xff) == 0x03 ? 3u : 2u};
}
inline u64 idOf(const ModelIds& m) {
    const u32 head = ((m.gcid & 0xff) << 24) | (((m.gcid >> 8) & 0xff) << 16) | ((m.variant & 0xff) << 8) | (m.type & 0xff);
    const u32 tail = ((m.number & 0xffff) << 16) | ((m.series & 0xff) << 8) | (m.format == 3 ? 0x03 : 0x02);
    return ((u64)head << 32) | tail;
}
/// The format of an amiibo.json: our "nx2_format", else by series (every Kirby Air Riders figure is format 3)
inline unsigned formatOf(long jsonFormat, unsigned series) {
    return jsonFormat == 3 || (jsonFormat < 0 && series == 0x1E) ? 3u : 2u;
}

/// The owner's Mii, copied from a registered real figure on a scan; the overlay gives it to virtual
/// figures without a Mii of their own, so games that need an owner (Kirby Air Riders) accept them
inline constexpr const char* kOwnerMii = "sdmc:/config/nx2-amiibo/owner-mii.bin";

/// The console's own Miis (Mii editor, mii:e); empty when the service fails
inline std::vector<MiiCharInfo> consoleMiis() {
    std::vector<MiiCharInfo> out;
    if (R_FAILED(miiInitialize(MiiServiceType_System))) return out;
    MiiDatabase db;
    if (R_SUCCEEDED(miiOpenDatabase(&db, MiiSpecialKeyCode_Normal))) {
        std::vector<MiiCharInfo> buf(100);
        s32 total = 0;
        if (R_SUCCEEDED(miiDatabaseGet1(&db, MiiSourceFlag_Database, buf.data(), (s32)buf.size(), &total)) && total > 0)
            out.assign(buf.begin(), buf.begin() + std::min<s32>(total, (s32)buf.size()));
        miiDatabaseClose(&db);
    }
    miiExit();
    return out;
}

/// A Mii's name in UTF-8 (CharInfo stores UTF-16, little-endian on the console)
inline std::string miiName(const MiiCharInfo& m) {
    std::string o;
    for (int i = 0; i < 10 && m.mii_name[i]; i++) {
        const unsigned c = m.mii_name[i];
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) o += (char)(0xC0 | c >> 6), o += (char)(0x80 | (c & 0x3F));
        else o += (char)(0xE0 | c >> 12), o += (char)(0x80 | ((c >> 6) & 0x3F)), o += (char)(0x80 | (c & 0x3F));
    }
    return o.empty() ? std::string("Mii") : o;
}

/// The owner for virtual amiibo without a Mii of their own: the console's first Mii, when none was set yet
inline bool ensureOwnerMii() {
    if (exists(kOwnerMii)) return false;
    const auto miis = consoleMiis();
    if (miis.empty()) return false;
    mkdir("sdmc:/config", 0777);
    mkdir("sdmc:/config/nx2-amiibo", 0777);
    return writeAll(kOwnerMii, &miis[0], sizeof(miis[0]));
}

/// Writes one virtual amiibo in emuiibo's format; returns its folder, or "" on failure
struct AmiiboFiles {
    u64 id = 0;
    std::string name;              // its name inside emuiibo
    std::string folderName;        // the folder's name (without the series folder)
    u8 uid[10]{};
    int uidLen = 7;
    NfpDate first{}, last{};
    u16 writeCounter = 0;
    u8 version = 0;
    const void* mii = nullptr;     // mii-charinfo.bin (0x58 bytes), if registered
    size_t miiSize = 0;
    const u8* area = nullptr;      // the game's save area
    size_t areaSize = 0;
    u32 accessId = 0;
    u64 programId = 0;
};

inline std::string dateJson(const NfpDate& d) {
    char b[64];
    std::snprintf(b, sizeof(b), "{\"y\":%u,\"m\":%u,\"d\":%u}", d.year, d.month, d.day);
    return b;
}

inline std::string writeAmiibo(const AmiiboFiles& a) {
    mkdir("sdmc:/emuiibo", 0777);
    mkdir(kAmiiboDir, 0777);
    const std::string base = std::string(kAmiiboDir) + "/" + seriesFolder(seriesOf(a.id)) + "/";
    mkdir(base.c_str(), 0777);
    std::string dir = base + a.folderName;
    for (int n = 2; exists(dir); n++) dir = base + a.folderName + " (" + std::to_string(n) + ")";
    if (mkdir(dir.c_str(), 0777) != 0) return "";

    std::string uuid = "[";
    for (int i = 0; i < 10; i++) uuid += std::to_string(i < a.uidLen ? a.uid[i] : 0) + (i < 9 ? "," : "");
    uuid += "]";
    const ModelIds m = modelOf(a.id);
    char ids[200];
    std::snprintf(ids, sizeof(ids), "{\"game_character_id\":%u,\"character_variant\":%u,\"figure_type\":%u,\"model_number\":%u,\"series\":%u}",
                  m.gcid, m.variant, m.type, m.number, m.series);
    std::string json = "{\n";
    json += "  \"first_write_date\": " + dateJson(a.first) + ",\n";
    json += "  \"id\": " + std::string(ids) + ",\n";
    json += "  \"last_write_date\": " + dateJson(a.last) + ",\n";
    json += "  \"mii_charinfo_file\": \"mii-charinfo.bin\",\n";
    json += "  \"name\": " + jsonEsc(a.name) + ",\n";
    if (m.format == 3) json += "  \"nx2_format\": 3,\n";   // Kirby Air Riders figure (emuiibo ignores it)
    json += "  \"uuid\": " + uuid + ",\n";
    json += "  \"use_random_uuid\": false,\n";
    json += "  \"version\": " + std::to_string(a.version) + ",\n";
    json += "  \"write_counter\": " + std::to_string(a.writeCounter) + "\n}\n";
    bool ok = writeText(dir + "/amiibo.json", json);
    ok &= writeText(dir + "/amiibo.flag", "");
    if (a.mii && a.miiSize) ok &= writeAll(dir + "/mii-charinfo.bin", a.mii, a.miiSize);
    std::string areas = "{\"areas\":[],\"current_area_access_id\":0}\n";
    if (a.area && a.areaSize && a.accessId) {
        mkdir((dir + "/areas").c_str(), 0777);
        char file[32];
        std::snprintf(file, sizeof(file), "/areas/0x%08X.bin", a.accessId);
        ok &= writeAll(dir + file, a.area, a.areaSize);
        const u64 pid = a.programId ? a.programId : 0x0100069000078000ULL;   // emuiibo's placeholder
        areas = "{\"areas\":[{\"program_id\":" + std::to_string(pid) + ",\"access_id\":" + std::to_string(a.accessId) +
                "}],\"current_area_access_id\":" + std::to_string(a.accessId) + "}\n";
    }
    ok &= writeText(dir + "/areas.json", areas);
    if (!ok) {
        removeTree(dir);
        return "";
    }
    return dir;
}

inline NfpDate today() {
    const time_t now = time(nullptr);
    const struct tm* t = localtime(&now);
    return {(u16)(t->tm_year + 1900), (u8)(t->tm_mon + 1), (u8)t->tm_mday};
}

// ---------------------------------------------------------------- the collection on the SD card

struct Owned {
    std::string dir;     // full path
    std::string rel;     // below emuiibo/amiibo
    std::string name;
    std::string group;   // the series folder, "" at the top
    u64 id = 0;
    bool area = false, mii = false;
    std::string uid;
};

inline std::vector<Owned> g_owned;
inline std::set<u64> g_ownedIds;

inline bool loadOwned(const std::string& rel, Owned& o) {
    const std::string dir = std::string(kAmiiboDir) + "/" + rel;
    const std::string j = readText(dir + "/amiibo.json");
    if (j.empty()) return false;
    const size_t idp = j.find("\"id\"");
    if (idp == std::string::npos) return false;
    const long g = jsonNum(j, "game_character_id", idp), v = jsonNum(j, "character_variant", idp), t = jsonNum(j, "figure_type", idp),
               n = jsonNum(j, "model_number", idp), s = jsonNum(j, "series", idp);
    if (g < 0 || v < 0 || t < 0 || n < 0 || s < 0) return false;
    o.dir = dir;
    o.rel = rel;
    o.id = idOf({(unsigned)g, (unsigned)v, (unsigned)t, (unsigned)n, (unsigned)s, formatOf(jsonNum(j, "nx2_format"), (unsigned)s)});
    const size_t slash = rel.rfind('/');
    o.group = slash == std::string::npos ? "" : rel.substr(0, slash);
    o.name = jsonStr(j, "name");
    if (o.name.empty()) o.name = slash == std::string::npos ? rel : rel.substr(slash + 1);
    o.mii = exists(dir + "/mii-charinfo.bin");
    o.area = !listDir(dir + "/areas", false).empty();
    const size_t up = j.find("\"uuid\"");
    if (up != std::string::npos) {
        size_t p = j.find('[', up);
        const size_t e = j.find(']', up);
        for (int k = 0; p != std::string::npos && p < e && k < 7; k++) {
            char b[4];
            std::snprintf(b, sizeof(b), "%02X", (unsigned)std::strtol(j.c_str() + p + 1, nullptr, 10));
            o.uid += (k ? ":" : "") + std::string(b);
            p = j.find(',', p + 1);
        }
    }
    return true;
}

inline void scanOwned() {
    g_owned.clear();
    g_ownedIds.clear();
    for (const std::string& top : listDir(kAmiiboDir, true)) {
        Owned o;
        if (loadOwned(top, o)) {
            g_owned.push_back(o);
            continue;
        }
        for (const std::string& sub : listDir(std::string(kAmiiboDir) + "/" + top, true))
            if (loadOwned(top + "/" + sub, o)) g_owned.push_back(o);
    }
    std::sort(g_owned.begin(), g_owned.end(), [](const Owned& a, const Owned& b) {
        const int c = strcasecmp(a.group.c_str(), b.group.c_str());
        return c ? c < 0 : strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    for (const Owned& o : g_owned) g_ownedIds.insert(o.id);
}

// ---------------------------------------------------------------- pictures

inline gfx::Image shrink(const unsigned char* d, int w, int h, int to) {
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
                    // premultiplied, so transparent pixels do not darken the edges
                    for (int c = 0; c < 3; c++) acc[c] += p[c] * p[3] / 255;
                    acc[3] += p[3];
                    n++;
                }
            uint8_t o[4];
            for (int c = 0; c < 3; c++) o[c] = acc[3] ? std::min(255u, acc[c] * 255 / acc[3]) : 0;
            o[3] = n ? acc[3] / n : 0;
            std::memcpy(&im.px[y * im.w + x], o, 4);
        }
    return im;
}

/// Downloads amiibo pictures from AmiiboAPI into sdmc:/emuiibo/.images/<id>.png (what the overlay shows too)
class Downloader {
public:
    /// Only once the user allowed the internet (settings); nothing goes online before
    void start() {
        if (m_started || m_tried) return;
        m_tried = true;
        mutexInit(&m_lock);
        mkdir("sdmc:/emuiibo", 0777);
        mkdir(kImgDir, 0777);
        m_net = R_SUCCEEDED(socketInitializeDefault());
        if (m_net) curl_global_init(CURL_GLOBAL_DEFAULT);
        if (m_net && R_SUCCEEDED(threadCreate(&m_thread, entry, this, nullptr, 0x40000, 0x2C, -2))) {
            threadStart(&m_thread);
            m_started = true;
        }
    }
    void stop() {
        m_run = false;
        if (m_started) {
            threadWaitForExit(&m_thread);
            threadClose(&m_thread);
        }
        if (m_net) {
            curl_global_cleanup();
            socketExit();
        }
    }
    /// Asks for the picture of an id (the newest request goes first: what is on screen)
    void want(u64 id) {
        if (!m_started) return;
        mutexLock(&m_lock);
        if (!m_queued.count(id) && !m_failed.count(id)) {
            m_queued.insert(id);
            m_queue.push_back(id);
        }
        mutexUnlock(&m_lock);
    }
    int done() const { return m_done; }
    int pending() {
        mutexLock(&m_lock);
        const int n = (int)m_queue.size() + (m_busy ? 1 : 0);
        mutexUnlock(&m_lock);
        return n;
    }
    bool online() const { return m_started; }
    bool m_tried = false;

private:
    static size_t write(void* p, size_t s, size_t n, void* u) {
        auto* v = static_cast<std::vector<u8>*>(u);
        v->insert(v->end(), (u8*)p, (u8*)p + s * n);
        return s * n;
    }

    // amiiboapi.org's pictures (8bitDream's AmiiboAPI, which has the newer figures), N3evin's original as the fallback
    bool fetch(u64 id) {
        static const char* const kHosts[] = {"8bitDream", "N3evin"};
        for (const char* host : kHosts)
            if (fetchFrom(host, id)) return true;
        return false;
    }

    bool fetchFrom(const char* host, u64 id) {
        char url[192];
        std::snprintf(url, sizeof(url), "https://raw.githubusercontent.com/%s/AmiiboAPI/master/images/icon_%08x-%08x.png",
                      host, (unsigned)(id >> 32), (unsigned)id);
        std::vector<u8> data;
        CURL* c = curl_easy_init();
        if (!c) return false;
        curl_easy_setopt(c, CURLOPT_URL, url);
        curl_easy_setopt(c, CURLOPT_USERAGENT, "NX2-Amiibo");
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 40L);
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &data);
        const CURLcode rc = curl_easy_perform(c);
        curl_easy_cleanup(c);
        if (rc != CURLE_OK || data.empty()) return false;
        int w, h, ch;
        unsigned char* px = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &ch, 4);
        if (!px) return false;
        // kept as they come (AmiiboAPI's are ~300-400 high), at most 720 high
        int ow = w, oh = h;
        if (h > 720) {
            oh = 720;
            ow = std::max(1, w * 720 / h);
        }
        std::vector<unsigned char> out(ow * oh * 4);
        if (ow != w || oh != h) stbir_resize_uint8(px, w, h, 0, out.data(), ow, oh, 0, 4);
        else std::memcpy(out.data(), px, out.size());
        stbi_image_free(px);
        const std::string path = std::string(kImgDir) + "/" + idString(id) + ".png", tmp = path + ".part";
        if (!stbi_write_png(tmp.c_str(), ow, oh, 4, out.data(), ow * 4)) {
            remove(tmp.c_str());
            return false;
        }
        remove(path.c_str());
        return rename(tmp.c_str(), path.c_str()) == 0;
    }

    static void entry(void* arg) {
        auto* self = static_cast<Downloader*>(arg);
        while (self->m_run) {
            u64 id = 0;
            mutexLock(&self->m_lock);
            if (!self->m_queue.empty()) {
                id = self->m_queue.back();
                self->m_queue.pop_back();
                self->m_busy = true;
            }
            mutexUnlock(&self->m_lock);
            if (!id) {
                svcSleepThread(40'000'000);
                continue;
            }
            const bool ok = exists(std::string(kImgDir) + "/" + idString(id) + ".png") || self->fetch(id);
            mutexLock(&self->m_lock);
            self->m_busy = false;
            self->m_queued.erase(id);
            if (!ok) self->m_failed.insert(id);
            mutexUnlock(&self->m_lock);
            if (ok) self->m_done++;
        }
    }

    Thread m_thread{};
    Mutex m_lock{};
    std::deque<u64> m_queue;
    std::set<u64> m_queued, m_failed;
    volatile bool m_run = true, m_busy = false;
    volatile int m_done = 0;
    bool m_net = false, m_started = false;
};
inline Downloader g_dl;

/// Decoded pictures by file, a few per frame (decoding takes a few ms each)
class Pictures {
public:
    void frame() {
        m_budget = 3;
        if (m_seenDone != g_dl.done()) {   // new downloads: look again for what was missing
            m_seenDone = g_dl.done();
            m_missing.clear();
        }
        if (m_cache.size() > 260) m_cache.clear();
    }
    /// The picture of an amiibo: amiibo.png in its folder, else the cache by id (downloaded when missing)
    const gfx::Image* get(u64 id, const std::string& folder = "") {
        if (!folder.empty()) {
            const std::string own = folder + "/amiibo.png";
            if (const gfx::Image* im = load(own, false)) return im;
        }
        if (!id) return nullptr;
        const std::string p = std::string(kImgDir) + "/" + idString(id) + ".png";
        const gfx::Image* im = load(p, true);
        if (!im && m_missing.count(p)) g_dl.want(id);
        return im;
    }

    /// The full-size picture (the showcase); one kept
    const gfx::Image* full(u64 id, const std::string& folder = "") {
        const std::string key = folder + "|" + idString(id);
        if (key == m_fullKey && m_full.ok()) return &m_full;
        std::string p = folder.empty() ? "" : folder + "/amiibo.png";
        if (p.empty() || !exists(p)) p = id ? std::string(kImgDir) + "/" + idString(id) + ".png" : "";
        if (p.empty()) return nullptr;
        if (p == m_fullPath && m_full.ok()) return &m_full;
        int w, h, ch;
        unsigned char* px = stbi_load(p.c_str(), &w, &h, &ch, 4);
        if (!px) return nullptr;
        m_full.w = w, m_full.h = h;
        m_full.px.resize(w * h);
        std::memcpy(m_full.px.data(), px, (size_t)w * h * 4);
        stbi_image_free(px);
        m_fullPath = p;
        m_fullKey = key;
        return &m_full;
    }

    /// Forget everything loaded (pictures were deleted)
    void reset() {
        m_cache.clear();
        m_missing.clear();
        m_full = gfx::Image{};
        m_fullKey.clear();
    }

private:
    gfx::Image m_full;
    std::string m_fullPath, m_fullKey;
    const gfx::Image* load(const std::string& p, bool remember) {
        auto it = m_cache.find(p);
        if (it != m_cache.end()) return it->second.ok() ? &it->second : nullptr;
        if (m_missing.count(p) || m_budget <= 0) return nullptr;
        m_budget--;
        int w, h, ch;
        unsigned char* px = stbi_load(p.c_str(), &w, &h, &ch, 4);
        if (!px) {
            m_missing.insert(p);
            (void)remember;
            return nullptr;
        }
        gfx::Image& im = m_cache[p];
        im = shrink(px, w, h, 224);   // cards and panels: up to ~150 layout units = 224 pixels
        stbi_image_free(px);
        return &im;
    }
    std::map<std::string, gfx::Image> m_cache;
    std::set<std::string> m_missing;
    int m_budget = 3, m_seenDone = 0;
};
inline Pictures g_pics;

// ---------------------------------------------------------------- widgets

inline std::vector<uint32_t> g_background;
inline gfx::Image g_logo;

inline void makeBackground() {
    g_background.assign(gfx::PW * gfx::PH, 0);
    for (int y = 0; y < gfx::PH; y++) {
        const uint32_t row = mix(cBg0, cBg1, (float)y / gfx::PH);
        for (int x = 0; x < gfx::PW; x++) g_background[y * gfx::PW + x] = row;
    }
    // soft coloured glows in the corners, as the logo's colours (layout units, drawn in pixels)
    auto glow = [&](int lcx, int lcy, int lr, uint32_t c, float strength) {
        const int cx = (int)(lcx * gfx::S), cy = (int)(lcy * gfx::S), r = (int)(lr * gfx::S);
        for (int y = std::max(0, cy - r); y < std::min(gfx::PH, cy + r); y++)
            for (int x = std::max(0, cx - r); x < std::min(gfx::PW, cx + r); x++) {
                const float d = std::sqrt((float)((x - cx) * (x - cx) + (y - cy) * (y - cy))) / r;
                if (d >= 1) continue;
                uint32_t& p = g_background[y * gfx::PW + x];
                p = mix(p, c, (1 - d) * (1 - d) * strength);
            }
    };
    glow(1180, 760, 520, cTabColour[0], 0.10f);
    glow(80, 820, 480, cTabColour[2], 0.08f);
    glow(1260, 40, 360, cTabColour[1], 0.06f);
    g_logo.w = kLogoW;
    g_logo.h = kLogoH;
    g_logo.px.resize(kLogoW * kLogoH);
    std::memcpy(g_logo.px.data(), kLogo, sizeof(kLogo));
}

inline const char* tabName(int i) {
    switch (i) {
        case 0: return L("Sammlung", "Collection");
        case 1: return L("Generator", "Generator");
        case 2: return L("Scannen", "Scan");
        default: return L("Spiele", "Games");
    }
}

inline int badge(const std::string& t, int x, int y, uint32_t c, int px);
inline void drawHeader(const std::string& right) {
    g_r.blit(g_background);
    g_r.rect(24, 16, 64, 64, rgba(245, 245, 247), 16);
    g_r.image(g_logo, 28, 20, 56, 56);
    const int tw = g_r.text("NX2 Amiibo", 104, 18, 32, cText);
    badge("by Pyro1992  v" APP_VERSION, 104 + tw + 14, 26, rgba(200, 40, 50), 13);
    g_r.text(L("Sammeln, erzeugen, scannen und in Spielen nutzen", "Collect, create, scan and use them in games"), 105, 56, 16, cDim);
    if (!right.empty()) g_r.text(right, gfx::W - 28 - g_r.textWidth(right, 18), 34, 18, cDim);
    // tabs
    int x = 24;
    const int y = 96;
    g_r.text(kL, x, y + 9, 22, cFaint);
    x += 34;
    for (int i = 0; i < 4; i++) {
        const int w = g_r.textWidth(tabName(i), 20) + 44;
        const bool on = g_tab == i;
        if (on) {
            g_r.rect(x, y, w, 40, alpha(cTabColour[i], 255), 20);
        } else {
            g_r.rect(x, y, w, 40, rgba(34, 38, 54), 20);
            g_r.circle(x + 16, y + 20, 4, cTabColour[i]);
        }
        g_r.textCentered(tabName(i), x + w / 2 + (on ? 0 : 6), y + 9, 20, on ? rgba(255, 255, 255) : cDim);
        x += w + 10;
    }
    g_r.text(kR, x + 4, y + 9, 22, cFaint);
}

inline std::string g_toast;
inline u64 g_toastUntil = 0;
inline void toast(const std::string& s) {
    g_toast = s;
    g_toastUntil = nowMs() + 3500;
}

inline void drawFooter(const std::string& hints) {
    g_r.rect(0, kFooterY, gfx::W, gfx::H - kFooterY, alpha(rgba(14, 15, 22), 235));
    g_r.rect(0, kFooterY, gfx::W, 1, rgba(44, 48, 66));
    g_r.text(hints, 28, kFooterY + 14, 19, cText, gfx::W - 260);
    const std::string exit = std::string(kPlus) + L(" Einstellungen", " Settings");
    g_r.text(exit, gfx::W - 28 - g_r.textWidth(exit, 19), kFooterY + 14, 19, cDim);
    if (!g_toast.empty() && nowMs() < g_toastUntil) {
        const int w = g_r.textWidth(g_toast, 20) + 48;
        g_r.rect((gfx::W - w) / 2, kFooterY - 62, w, 46, rgba(0, 0, 0, 225), 23);
        g_r.rect((gfx::W - w) / 2 + 14, kFooterY - 45, 12, 12, cTabColour[g_tab], 6);
        g_r.textCentered(g_toast, gfx::W / 2 + 10, kFooterY - 50, 20, cText, w - 50);
    }
}

/// A small coloured label
inline int badge(const std::string& t, int x, int y, uint32_t c, int px = 14) {
    const int w = g_r.textWidth(t, px) + 18;
    g_r.rect(x, y, w, px + 10, c, (px + 10) / 2);
    g_r.text(t, x + 9, y + 4, px, rgba(255, 255, 255));
    return w;
}

/// The amiibo's picture on a soft round plate, or its first letter
inline void plate(const gfx::Image* im, const std::string& name, int cx, int cy, int r, uint32_t accent) {
    g_r.circle(cx, cy, r, mix(rgba(52, 58, 80), accent, 0.12f));
    if (im) {
        g_r.image(*im, cx - r + 6, cy - r + 6, 2 * r - 12, 2 * r - 12);
    } else {
        g_r.textCentered(name.substr(0, 1), cx, cy - r / 2, r, cFaint);
    }
}

/// A card of the picture grids: picture, name, a second line; marked when selected
inline void card(int x, int y, int w, int h, bool cur, bool picked, const gfx::Image* im, const std::string& name,
                 const std::string& sub, uint32_t accent, const std::string& tag = "", uint32_t tagColour = 0) {
    if (cur) g_r.rect(x - 4, y - 4, w + 8, h + 8, accent, 20);
    g_r.rect(x, y, w, h, cur ? cCardHi : cCard, 16);
    const int r = std::min(w, h - 52) / 2 - 6;
    plate(im, name, x + w / 2, y + 10 + r, r, accent);
    g_r.textCentered(name, x + w / 2, y + h - 44, 16, cText, w - 16);
    g_r.textCentered(sub, x + w / 2, y + h - 22, 13, cDim, w - 16);
    if (picked) {
        g_r.circle(x + w - 20, y + 20, 13, accent);
        // the check mark drawn (the console's font has no ✓)
        const float cx = x + w - 20, cy = y + 20;
        g_r.line(cx - 6, cy + 0.5f, cx - 2, cy + 4.5f, 3, rgba(255, 255, 255));
        g_r.line(cx - 2, cy + 4.5f, cx + 6, cy - 4.5f, 3, rgba(255, 255, 255));
    }
    if (!tag.empty()) badge(tag, x + 8, y + 8, tagColour, 12);
}

/// A thin scroll bar
inline void scrollbar(int x, int y, int h, int first, int visible, int total) {
    if (total <= visible) return;
    const int bh = std::max(30, h * visible / total), by = y + (h - bh) * first / std::max(1, total - visible);
    g_r.rect(x, y, 4, h, rgba(44, 48, 64), 2);
    g_r.rect(x, by, 4, bh, cDim, 2);
}

/// A box of choices over the current screen (drawn by redraw); the index picked, or -1 for B
/// Splits text at spaces into lines of at most maxW (layout units) at size px
inline std::vector<std::string> wrapText(const std::string& t, int px, int maxW) {
    std::vector<std::string> out;
    std::string line, word;
    auto flush = [&] {
        if (!line.empty()) out.push_back(line);
        line.clear();
    };
    for (size_t i = 0; i <= t.size(); i++) {
        if (i < t.size() && t[i] != ' ') {
            word += t[i];
            continue;
        }
        if (word.empty()) continue;
        const std::string cand = line.empty() ? word : line + " " + word;
        if (!line.empty() && g_r.textWidth(cand, px) > maxW) {
            flush();
            line = word;
        } else {
            line = cand;
        }
        word.clear();
    }
    flush();
    if (out.empty()) out.push_back("");
    return out;
}

template <class Redraw>
int choose(const std::string& title, const std::vector<std::string>& lines, const std::vector<std::string>& opts, Redraw redraw) {
    int sel = 0;
    while (appletMainLoop()) {
        padUpdate(&g_pad);
        const u64 d = padGetButtonsDown(&g_pad);
        if (d & HidNpadButton_B) return -1;
        if (d & HidNpadButton_A) return sel;
        if (d & HidNpadButton_AnyUp) sel = (sel + (int)opts.size() - 1) % (int)opts.size();
        if (d & HidNpadButton_AnyDown) sel = (sel + 1) % (int)opts.size();
        redraw();
        g_r.rect(0, 0, gfx::W, gfx::H, cShade);
        const int w = 860;
        // long lines wrap at spaces; a warning line stands out
        std::vector<std::pair<std::string, uint32_t>> rows;
        for (const auto& l : lines) {
            const bool warn = l.rfind("WARNUNG", 0) == 0 || l.rfind("WARNING", 0) == 0;
            for (const auto& part : wrapText(l, 18, w - 60)) rows.push_back({part, warn ? cYellow : cDim});
        }
        const int h = 120 + (int)rows.size() * 28 + (int)opts.size() * 58, x = (gfx::W - w) / 2, y = (gfx::H - h) / 2;
        g_r.rect(x, y, w, h, cPanel, 20);
        g_r.rect(x, y, w, 6, cTabColour[g_tab], 3);
        g_r.textCentered(title, gfx::W / 2, y + 24, 26, cText, w - 40);
        int ty = y + 70;
        for (auto& r : rows) {
            g_r.textCentered(r.first, gfx::W / 2, ty, 18, r.second, w - 40);
            ty += 28;
        }
        ty += 10;
        for (int i = 0; i < (int)opts.size(); i++) {
            g_r.rect(x + 40, ty, w - 80, 46, i == sel ? cCardHi : cCard, 14);
            if (i == sel) g_r.rect(x + 40, ty + 8, 5, 30, cTabColour[g_tab], 2);
            g_r.textCentered(opts[i], gfx::W / 2, ty + 11, 20, cText, w - 120);
            ty += 58;
        }
        g_r.textCentered(std::string(kA) + L(" Wählen    ", " Select    ") + kB + L(" Abbrechen", " Cancel"), gfx::W / 2, y + h - 32, 16, cDim);
        g_r.present();
        gfx::pace();
    }
    return -1;
}

/// A progress box (one frame)
inline void progress(const std::string& title, const std::string& line, int done, int total) {
    g_r.blit(g_background);
    const int w = 660, h = 190, x = (gfx::W - w) / 2, y = (gfx::H - h) / 2;
    g_r.rect(x, y, w, h, cPanel, 20);
    g_r.image(g_logo, x + 24, y + 22, 44, 44);
    g_r.text(title, x + 84, y + 30, 26, cText);
    g_r.text(line, x + 40, y + 92, 18, cDim, w - 80);
    g_r.rect(x + 40, y + 132, w - 80, 18, rgba(50, 56, 74), 9);
    if (total > 0) g_r.rect(x + 40, y + 132, std::max(18, (w - 80) * done / total), 18, cTabColour[g_tab], 9);
    g_r.text(std::to_string(done) + " / " + std::to_string(total), x + w - 40 - g_r.textWidth(std::to_string(done) + " / " + std::to_string(total), 15), y + 158, 15, cDim);
    g_r.present();
}

/// Key repeat for the directions: the buttons that step this frame
inline u64 repeatDirs(u64 down, u64 held) {
    static u64 since = 0, last = 0;
    const u64 dirs = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
    const u64 now = nowMs();
    u64 step = down & dirs;
    if (held & dirs) {
        if (down & dirs) since = now;
        else if (now - since > 350 && now - last > 60) {
            step = held & dirs;
            last = now;
        }
    }
    return step;
}

/// Moves a grid cursor; keeps the first visible row so the cursor shows
inline void gridMove(int& cur, int& first, int total, int cols, int rows, u64 step) {
    if (total <= 0) {
        cur = first = 0;
        return;
    }
    if (step & HidNpadButton_AnyLeft) cur--;
    if (step & HidNpadButton_AnyRight) cur++;
    if (step & HidNpadButton_AnyUp) cur -= cols;
    if (step & HidNpadButton_AnyDown) cur += cols;
    cur = std::clamp(cur, 0, total - 1);
    const int row = cur / cols;
    if (row < first) first = row;
    if (row >= first + rows) first = row - rows + 1;
}

}  // namespace app
