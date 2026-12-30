// Settings (+ opens them): language, update check through GitHub releases, pictures, exit.
//
// Updates: https://api.github.com/repos/<kRepo>/releases/latest -> tag "v1.2.3" / "1.2.3" and the
// assets nx2-amiibo.nro and nx2-amiibo.ovl. Downloaded with certificate checks on, size checked
// against the release, the NRO's "NRO0" magic checked, then put over the running files (the app
// is in memory; the new one runs from the next start).
#pragma once
#include <atomic>
#include <functional>
#include "common.hpp"
#include "compat_parse.hpp"
#include "tab_games.hpp"

namespace app::settings {

constexpr const char* kRepo = "Pyro1992/nx2-amiibo";
constexpr const char* kCfgDir = "sdmc:/config/nx2-amiibo";
inline std::string g_seenVersion;   // the version whose changes were shown (settings.ini seen_version)
inline bool g_hadSettings = false;  // settings.ini existed at start (an update, not a fresh install)
constexpr const char* kCfg = "sdmc:/config/nx2-amiibo/settings.ini";
constexpr const char* kOvl = "sdmc:/switch/.overlays/nx2-amiibo.ovl";

inline bool g_open = false;
inline bool g_quit = false;
inline int g_cur = 0;
inline bool g_autoCheck = true;
inline bool& g_online = app::g_allowOnline;   // internet allowed (pictures + updates); off until the user says yes
inline bool g_onlineAsked = false;
inline std::string g_selfPath = "sdmc:/switch/nx2-amiibo/nx2-amiibo.nro";

// ---------------------------------------------------------------- settings file

inline void load() {
    const std::string t = readText(kCfg);
    for (size_t i = 0; i < t.size();) {
        size_t e = t.find('\n', i);
        if (e == std::string::npos) e = t.size();
        const std::string line = t.substr(i, e - i);
        i = e + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "language") g_langSetting = std::clamp(atoi(v.c_str()), 0, 2);
        if (k == "update_check") g_autoCheck = atoi(v.c_str()) != 0;
        if (k == "online") g_online = atoi(v.c_str()) != 0;
        if (k == "online_asked") g_onlineAsked = atoi(v.c_str()) != 0;
        if (k == "fps_module") app::g_fpsModule = atoi(v.c_str()) != 0;
        if (k == "show_fps") g_r.showFps = atoi(v.c_str()) != 0;
        if (k == "seen_version") g_seenVersion = v;
    }
    g_hadSettings = !t.empty();
    applyLanguage();
}

inline void save() {
    mkdir("sdmc:/config", 0777);
    mkdir(kCfgDir, 0777);
    writeText(kCfg, "language=" + std::to_string(g_langSetting) + "\nupdate_check=" + std::to_string(g_autoCheck ? 1 : 0) +
                        "\nonline=" + std::to_string(g_online ? 1 : 0) + "\nonline_asked=" + std::to_string(g_onlineAsked ? 1 : 0) +
                        "\nfps_module=" + std::to_string(app::g_fpsModule ? 1 : 0) +
                        "\nshow_fps=" + std::to_string(g_r.showFps ? 1 : 0) +
                        "\nseen_version=" + g_seenVersion + "\n");
}

/// The changes of a version, shown once at the first start after an update
struct Changes { const char* version; std::vector<std::pair<const char*, const char*>> lines; };
inline const std::vector<Changes>& changeLog() {
    static const std::vector<Changes> log = {
        {"1.3.0", {
            {"Tab Spiele (Minus): ein Modul für alle Spiele läuft jetzt mit dem normalen kaiHEN 1.0.0.",
             "Games tab (Minus): one module for all games now works with the regular kaiHEN 1.0.0."},
            {"Einzelne Spiele lassen sich davon ausnehmen (Spiel wählen, Minus).",
             "Single games can be left out of it (select the game, Minus)."},
            {"Mit Lite Salt wird kein zweiter FPS-Zähler mehr eingebaut.",
             "With Lite Salt, no second FPS counter is built in any more."}}},
        {"1.2.0", {
            {"Overlay: zeigt die Amiibo, die das laufende Spiel unterstützt, und welche dir fehlen.",
             "Overlay: lists the amiibo the running game supports, and the ones you lack."},
            {"Einstellungen: amiibo-Datenbank aktualisieren lädt auch neue Spiele für diese Liste.",
             "Settings: updating the amiibo database also loads new games for that list."},
            {"Overlay: oben rechts steht, welches Modul im Spiel läuft.",
             "Overlay: the top right shows which module runs in the game."},
            {"Experimentell, Tab Spiele (Minus): ein Modul für alle Spiele. Braucht ein kaiHEN, das /kaihen/subsdks lädt.",
             "Experimental, Games tab (Minus): one module for all games. Needs a kaiHEN that loads /kaihen/subsdks."}}},
        {"1.1.0", {
            {"Kirby-Air-Riders-Figuren im Generator; das Spiel liest und speichert sie (zum Speichern das amiibo erneut auflegen).",
             "Kirby Air Riders figures in the generator; the game reads and saves them (place the amiibo again to save)."},
            {"Besitzer-Mii: virtuelle amiibo bekommen den ersten Mii der Konsole, wählbar in den Einstellungen.",
             "Owner Mii: virtual amiibo get the console's first Mii, to be chosen in the settings."},
            {"Einstellungen: amiibo-Datenbank aktualisieren (amiiboapi.org) und FPS-Anzeige.",
             "Settings: update the amiibo database (amiiboapi.org) and an FPS display."},
            {"Vitrine flüssig (~60 fps), Bilder der neuesten Figuren.",
             "Smooth showcase (~60 fps), pictures of the newest figures."},
            {"Nach dem Update: im Tab Spiele Y drücken, um das Modul in den Spielen zu aktualisieren.",
             "After the update: press Y in the Games tab to update the module in your games."}}},
    };
    return log;
}

/// Once after an update (not on a fresh install): what changed in this version
template <class Redraw>
void whatsNew(Redraw redraw) {
    if (g_seenVersion == APP_VERSION) return;
    const bool show = g_hadSettings;
    g_seenVersion = APP_VERSION;
    save();
    if (!show) return;
    for (const Changes& c : changeLog()) {
        if (std::strcmp(c.version, APP_VERSION) != 0) continue;
        std::vector<std::string> lines;
        for (const auto& l : c.lines) lines.push_back(std::string("- ") + L(l.first, l.second));
        choose(std::string(L("Neu in Version ", "New in version ")) + APP_VERSION, lines, {L("OK", "OK")}, redraw);
    }
}

// ---------------------------------------------------------------- updates

struct Release {
    std::string tag, nroUrl, ovlUrl;
    long nroSize = 0, ovlSize = 0;
};

enum class Up { Idle, Checking, None, Newer, Current, Error, Installing, Installed };
inline std::atomic<int> g_up{(int)Up::Idle};
inline Release g_rel;
inline std::string g_upErr;
inline bool g_askedAtStart = false;

inline size_t curlWrite(void* p, size_t sz, size_t n, void* ud) {
    static_cast<std::string*>(ud)->append(static_cast<char*>(p), sz * n);
    return sz * n;
}

/// GET with certificate checks; "" and err set on failure
inline std::string fetch(const std::string& url, std::string& err, long* httpCode = nullptr, bool api = false) {
    std::string data;
    CURL* c = curl_easy_init();
    if (!c) {
        err = "curl";
        return "";
    }
    struct curl_slist* hdr = nullptr;
    if (api) hdr = curl_slist_append(hdr, "Accept: application/vnd.github+json");
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "NX2-Amiibo-Updater");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &data);
    if (hdr) curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdr);
    const CURLcode rc = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    if (hdr) curl_slist_free_all(hdr);
    if (httpCode) *httpCode = code;
    if (rc != CURLE_OK) {
        err = curl_easy_strerror(rc);
        return "";
    }
    if (code >= 400) {
        err = "HTTP " + std::to_string(code);
        return "";
    }
    return data;
}

/// 1.2.3 vs 1.2.10 (a leading v is ignored); >0 when a is newer
inline int compareVersions(std::string a, std::string b) {
    auto parts = [](std::string s) {
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
        std::vector<int> v;
        int n = 0;
        bool any = false;
        for (char ch : s) {
            if (ch >= '0' && ch <= '9') {
                n = n * 10 + (ch - '0');
                any = true;
            } else if (ch == '.') {
                v.push_back(n);
                n = 0;
                any = false;
            } else {
                break;   // "-test" and the like end the number
            }
        }
        if (any || v.empty()) v.push_back(n);
        while (v.size() < 3) v.push_back(0);
        return v;
    };
    const auto x = parts(a), y = parts(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); i++) {
        const int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p > q ? 1 : -1;
    }
    return 0;
}

/// The release's tag and assets: each asset's "browser_download_url" (its file name is the last
/// part), its "size" is the last one before the url (an asset's "uploader" object comes earlier)
inline void parseRelease(const std::string& j, Release& r) {
    r = Release{};
    r.tag = jsonStr(j, "tag_name");
    const size_t assets = j.find("\"assets\"");
    if (assets == std::string::npos) return;
    const std::string key = "\"browser_download_url\"";
    for (size_t pos = j.find(key, assets); pos != std::string::npos; pos = j.find(key, pos + key.size())) {
        const size_t q1 = j.find('"', j.find(':', pos + key.size()));
        if (q1 == std::string::npos) break;
        const size_t q2 = j.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        const std::string url = j.substr(q1 + 1, q2 - q1 - 1);
        const std::string name = url.substr(url.rfind('/') + 1);
        const size_t sz = j.rfind("\"size\"", pos);
        const long size = sz != std::string::npos && sz > assets ? jsonNum(j, "size", sz) : 0;
        if (name == "nx2-amiibo.nro") r.nroUrl = url, r.nroSize = size;
        if (name == "nx2-amiibo.ovl") r.ovlUrl = url, r.ovlSize = size;
    }
}

inline Thread g_checkThread;
inline bool g_checkThreadUp = false;

inline void checkNow() {
    g_up = (int)Up::Checking;
    std::string err;
    long code = 0;
    const std::string j = fetch(std::string("https://api.github.com/repos/") + kRepo + "/releases/latest", err, &code, true);
    if (j.empty()) {
        g_upErr = err;
        g_up = (int)(code == 404 ? Up::None : Up::Error);
        return;
    }
    Release r;
    parseRelease(j, r);
    if (r.tag.empty() || r.nroUrl.empty()) {
        g_up = (int)Up::None;
        return;
    }
    g_rel = r;
    g_up = (int)(compareVersions(r.tag, APP_VERSION) > 0 ? Up::Newer : Up::Current);
}

inline void checkInBackground() {
    if (!g_online || !g_dl.online() || g_up == (int)Up::Checking || g_up == (int)Up::Installing) return;
    if (g_checkThreadUp) {
        threadWaitForExit(&g_checkThread);
        threadClose(&g_checkThread);
        g_checkThreadUp = false;
    }
    g_up = (int)Up::Checking;
    if (R_SUCCEEDED(threadCreate(&g_checkThread, [](void*) { checkNow(); }, nullptr, nullptr, 0x20000, 0x2C, -2))) {
        g_checkThreadUp = true;
        threadStart(&g_checkThread);
    } else {
        g_up = (int)Up::Error;
    }
}

inline void stopThread() {
    if (g_checkThreadUp) {
        threadWaitForExit(&g_checkThread);
        threadClose(&g_checkThread);
        g_checkThreadUp = false;
    }
}

/// Download one file and put it at dst (tmp + rename); "" or an error
inline std::string fetchTo(const std::string& url, long size, const std::string& dst, bool nro) {
    std::string err;
    const std::string data = fetch(url, err);
    if (data.empty()) return err.empty() ? "leer" : err;
    if (size > 0 && (long)data.size() != size) return L("Größe stimmt nicht", "size mismatch");
    if (nro && (data.size() < 0x20 || std::memcmp(data.data() + 0x10, "NRO0", 4) != 0)) return L("keine NRO-Datei", "not an NRO file");
    const std::string tmp = dst + ".part";
    if (!writeAll(tmp, data.data(), data.size())) return L("Schreiben fehlgeschlagen", "writing failed");
    remove(dst.c_str());
    if (rename(tmp.c_str(), dst.c_str()) != 0) return L("Umbenennen fehlgeschlagen", "rename failed");
    return "";
}

inline void drawPage();

inline void install() {
    if (g_up != (int)Up::Newer) return;
    g_up = (int)Up::Installing;
    progress(L("Update wird geladen", "Downloading update"), "NX2 Amiibo " + g_rel.tag, 0, 2);
    std::string e = fetchTo(g_rel.nroUrl, g_rel.nroSize, g_selfPath, true);
    if (e.empty() && !g_rel.ovlUrl.empty()) {
        progress(L("Update wird geladen", "Downloading update"), L("Overlay", "Overlay"), 1, 2);
        mkdir("sdmc:/switch/.overlays", 0777);
        e = fetchTo(g_rel.ovlUrl, g_rel.ovlSize, kOvl, false);
    }
    if (!e.empty()) {
        g_upErr = e;
        g_up = (int)Up::Error;
        toast(std::string(L("Update fehlgeschlagen: ", "Update failed: ")) + e);
        return;
    }
    g_up = (int)Up::Installed;
    const int c = choose(L("Update installiert", "Update installed"),
                         {"NX2 Amiibo " + g_rel.tag, L("Die neue Version läuft ab dem nächsten Start.", "The new version runs from the next start."),
                          L("Ein offenes Overlay erst nach einem Neustart von Ultrahand.", "An open overlay only after Ultrahand restarts.")},
                         {L("App jetzt beenden", "Exit the app now"), L("Später", "Later")}, [] { drawPage(); });
    if (c == 0) g_quit = true;
}

/// At start, once the check came back: ask if there is a newer one
inline void startupPrompt(const std::function<void()>& redraw) {
    if (g_askedAtStart || g_up != (int)Up::Newer) return;
    g_askedAtStart = true;
    const int c = choose(L("Update verfügbar", "Update available"),
                         {"NX2 Amiibo " + g_rel.tag + L(" ist da (du hast ", " is out (you have ") + "v" APP_VERSION ")."},
                         {L("Jetzt installieren", "Install now"), L("Später", "Later")}, redraw);
    if (c == 0) install();
}

// ---------------------------------------------------------------- internet

/// The warning shown before anything goes online; true = the user allows it
inline bool askOnline(const std::function<void()>& redraw) {
    const int c = choose(L("Internet verwenden?", "Use the internet?"),
                         {L("Für Figurenbilder und Updates (nur GitHub, nie Nintendo).", "For figure pictures and updates (GitHub only, never Nintendo)."),
                          L("WARNUNG: Mit Homebrew nie ohne 90DNS und mit IPv6 an online gehen!", "WARNING: never go online with homebrew without 90DNS and with IPv6 on!"),
                          L("Auch 90DNS ist nicht 100 % sicher. Auf eigene Gefahr.", "90DNS is not 100% safe either. At your own risk."),
                          L("Ohne Internet geht alles andere genauso.", "Everything else works the same without internet.")},
                         {L("Offline bleiben", "Stay offline"), L("Internet verwenden", "Use the internet")}, redraw);
    return c == 1;
}

inline void setOnline(bool on) {
    g_online = on;
    g_onlineAsked = true;
    save();
    if (on) {
        g_dl.start();
        g_pics.reset();   // pictures that were missing get asked for again
    }
}

/// First start: ask once
inline void firstStartQuestion(const std::function<void()>& redraw) {
    if (g_onlineAsked) return;
    setOnline(askOnline(redraw));
}

// ---------------------------------------------------------------- page

inline std::string statusText() {
    switch ((Up)g_up.load()) {
        case Up::Checking: return L("Suche ...", "Checking ...");
        case Up::None: return L("Noch keine Veröffentlichung", "No release yet");
        case Up::Newer: return g_rel.tag + L(" verfügbar", " available");
        case Up::Current: return L("Aktuell", "Up to date");
        case Up::Error: return std::string(L("Fehler: ", "Error: ")) + g_upErr;
        case Up::Installing: return L("Wird installiert ...", "Installing ...");
        case Up::Installed: return L("Installiert: neu starten", "Installed: restart");
        default: return !g_online ? L("Internet aus", "Internet off") : g_dl.online() ? L("Noch nicht gesucht", "Not checked yet") : L("Offline", "Offline");
    }
}

/// A JSON string's text from just after its opening quote; escapes resolved (\uXXXX to UTF-8)
inline std::string jsonText(const std::string& j, size_t p, size_t* end) {
    std::string o;
    while (p < j.size() && j[p] != '"') {
        char c = j[p++];
        if (c != '\\' || p >= j.size()) { o += c; continue; }
        c = j[p++];
        if (c == 'u' && p + 4 <= j.size()) {
            unsigned cp = (unsigned)std::strtoul(j.substr(p, 4).c_str(), nullptr, 16);
            p += 4;
            if (cp < 0x80) o += (char)cp;
            else if (cp < 0x800) o += (char)(0xC0 | cp >> 6), o += (char)(0x80 | (cp & 0x3F));
            else o += (char)(0xE0 | cp >> 12), o += (char)(0x80 | ((cp >> 6) & 0x3F)), o += (char)(0x80 | (cp & 0x3F));
        } else {
            o += c == 'n' ? ' ' : c == 't' ? ' ' : c;   // \" \\ \/ and the rest as themselves
        }
    }
    if (end) *end = p;
    return o;
}

/// The value of "key" in the object text obj, "" when missing
inline std::string jsonField(const std::string& obj, const char* key) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = obj.find(k);
    if (p == std::string::npos) return "";
    p = obj.find(':', p + k.size());
    if (p == std::string::npos) return "";
    p = obj.find('"', p);
    return p == std::string::npos ? "" : jsonText(obj, p + 1, nullptr);
}

/// Downloads which amiibo each game reads and saves it as kCompatFile, for the overlay and the Games tab.
/// Returns the number of games, 0 when it failed (the old file stays).
inline int updateCompat() {
    std::string err, out;
    const std::string j = fetch("https://www.amiiboapi.org/api/amiibo/?showgames", err);
    if (j.empty()) return 0;
    const int games = compat::toText(j, [](const std::string& o, const char* k) { return jsonField(o, k); }, out);
    if (games < 40) return 0;   // not the answer we know
    if (!writeText(kCompatFile, out)) return 0;
    games::forgetCompat();
    return games;
}

/// Downloads amiiboapi.org's lists, saves them (kDbFile, kCompatFile) and reloads the database
inline void updateDb() {
    progress(L("amiibo-Datenbank", "amiibo database"), "amiiboapi.org", 0, 3);
    std::string err;
    const std::string j = fetch("https://www.amiiboapi.org/api/amiibo/", err);
    if (j.empty()) {
        toast(std::string(L("Datenbank: Laden fehlgeschlagen: ", "Database: download failed: ")) + err);
        return;
    }
    progress(L("amiibo-Datenbank", "amiibo database"), L("wird gelesen", "reading"), 1, 3);
    std::string out;
    std::set<int> seriesSeen;
    int figures = 0;
    // each figure is one flat object: {"amiiboSeries":..,"head":..,"name":..,"tail":..} (no nested braces but "release")
    for (size_t p = j.find("\"head\""); p != std::string::npos; p = j.find("\"head\"", p + 1)) {
        const size_t a = j.rfind('{', p), b = j.find('}', p);
        if (a == std::string::npos || b == std::string::npos) break;
        // "release" holds an object: take the figure's object up to the "type" field after it
        size_t e = j.find("\"type\"", p);
        e = e == std::string::npos ? b : j.find('}', e);
        const std::string obj = j.substr(a, (e == std::string::npos ? b : e) - a + 1);
        const std::string head = jsonField(obj, "head"), tail = jsonField(obj, "tail"), name = jsonField(obj, "name");
        if (head.size() != 8 || tail.size() != 8 || name.empty()) continue;
        out += "F\t" + head + tail + "\t" + name + "\n";
        figures++;
        const int sid = (int)std::strtol(tail.substr(4, 2).c_str(), nullptr, 16);
        const std::string sname = jsonField(obj, "amiiboSeries");
        if (!sname.empty() && seriesSeen.insert(sid).second) {
            char b2[8];
            std::snprintf(b2, sizeof(b2), "S\t%02x\t", sid);
            out += b2 + sname + "\n";
        }
    }
    if (figures < 100) {   // not the list we know: keep the old file
        toast(L("Datenbank: unerwartete Antwort, nichts geändert", "Database: unexpected answer, nothing changed"));
        return;
    }
    const int before = kDbCount;
    mkdir("sdmc:/config", 0777);
    mkdir(kCfgDir, 0777);
    if (!writeText(kDbFile, out)) {
        toast(L("Datenbank: Speichern fehlgeschlagen", "Database: saving failed"));
        return;
    }
    loadDb();
    generator::g_series = -1;
    generator::rebuild();
    progress(L("amiibo-Datenbank", "amiibo database"), L("unterstützte Spiele", "supported games"), 2, 3);
    const int games = updateCompat();
    toast(std::to_string(kDbCount) + L(" Figuren in der Datenbank (", " figures in the database (") +
          (kDbCount > before ? "+" + std::to_string(kDbCount - before) + L(" neu)", " new)") : std::string(L("aktuell)", "up to date)"))) +
          (games ? ", " + std::to_string(games) + L(" Spiele", " games") : std::string(L(", Spieleliste nicht geladen", ", game list not loaded"))));
}

constexpr int kItems = 10;
constexpr int kPitch = 41;   // row pitch: ten rows above the status lines

inline void drawPage() {
    drawHeader(L("Einstellungen", "Settings"));
    const int x = 200, w = gfx::W - 400, y0 = kContentY - 6;
    g_r.rect(x, y0, w, kContentH + 6, alpha(cPanel, 240), 20);
    g_r.text(L("Einstellungen", "Settings"), x + 28, y0 + 20, 26, cText);
    const std::string ver = "v" APP_VERSION "  by Pyro1992";
    g_r.text(ver, x + w - 28 - g_r.textWidth(ver, 16), y0 + 28, 16, cDim);
    const char* lang = g_langSetting == 1 ? "Deutsch" : g_langSetting == 2 ? "English" : L("Wie die Konsole", "Like the console");
    const std::string up = (Up)g_up.load() == Up::Newer ? std::string(L("Installieren: ", "Install: ")) + g_rel.tag : std::string(L("Jetzt suchen", "Check now"));
    struct Row {
        std::string name, value;
        uint32_t vc;
    };
    const Row rows[kItems] = {
        {L("Sprache", "Language"), lang, cText},
        {L("Internet verwenden (Bilder + Updates)", "Use the internet (pictures + updates)"), g_online ? L("An", "On") : L("Aus", "Off"), g_online ? cYellow : cGrey},
        {L("Beim Start nach Updates suchen", "Check for updates at start"), g_autoCheck ? L("An", "On") : L("Aus", "Off"), g_autoCheck ? cGreen : cGrey},
        {L("Updates (GitHub)", "Updates (GitHub)"), up, (Up)g_up.load() == Up::Newer ? cYellow : cText},
        {L("Bilder neu laden (volle Größe)", "Reload pictures (full size)"), "", cText},
        {L("Experte: FPS-Zähler im Modul (Switch 1)", "Expert: FPS counter in the module (Switch 1)"), app::g_fpsModule ? L("An", "On") : L("Aus", "Off"), app::g_fpsModule ? cYellow : cGrey},
        {L("Besitzer für virtuelle amiibo (Mii)", "Owner for virtual amiibo (Mii)"),
         exists(kOwnerMii) ? L("Gesetzt", "Set") : L("Keiner", "None"), exists(kOwnerMii) ? cGreen : cGrey},
        {L("FPS-Anzeige in der App", "FPS display in the app"), g_r.showFps ? L("An", "On") : L("Aus", "Off"), g_r.showFps ? cYellow : cGrey},
        {L("amiibo-Datenbank aktualisieren (amiiboapi.org)", "Update the amiibo database (amiiboapi.org)"),
         std::to_string(kDbCount) + L(" Figuren", " figures"), cText},
        {L("App beenden", "Exit the app"), "", cText},
    };
    for (int i = 0; i < kItems; i++) {
        const int ry = y0 + 70 + i * kPitch;
        const bool cur = i == g_cur;
        if (cur) g_r.rect(x + 20, ry - 3, w - 40, kPitch - 2, cTabColour[g_tab], 16);
        g_r.rect(x + 23, ry, w - 46, kPitch - 8, cur ? cCardHi : cCard, 14);
        g_r.text(rows[i].name, x + 44, ry + 9, 20, cText, w - 380);
        if (!rows[i].value.empty()) {
            const int vw = g_r.textWidth(rows[i].value, 18);
            g_r.text(rows[i].value, x + w - 44 - vw, ry + 10, 18, rows[i].vc);
        }
    }
    // status left, the repository right, on one line: nine rows leave no room for a second one
    const std::string repo = std::string("github.com/") + kRepo;
    const int repoW = g_r.textWidth(repo, 15);
    const int lineY = y0 + 70 + kItems * kPitch + 2;
    g_r.text(std::string(L("Status: ", "Status: ")) + statusText(), x + 44, lineY, 16, cDim, w - 88 - repoW - 24);
    g_r.text(repo, x + w - 44 - repoW, lineY + 1, 15, cFaint);
    drawFooter(std::string(kA) + L(" Ändern / Ausführen   ", " Change / Run   ") + kB + L(" Zurück", " Back"));
}

inline void open() {
    g_open = true;
    g_cur = 0;
}

/// Returns false when the page closed
inline void input(u64 down, u64 step) {
    if (down & (HidNpadButton_B | HidNpadButton_Plus)) {
        g_open = false;
        return;
    }
    if (step & HidNpadButton_AnyUp) g_cur = (g_cur + kItems - 1) % kItems;
    if (step & HidNpadButton_AnyDown) g_cur = (g_cur + 1) % kItems;
    const bool left = down & HidNpadButton_AnyLeft, right = down & HidNpadButton_AnyRight;
    if (!(down & HidNpadButton_A) && !(g_cur == 0 && (left || right))) return;
    switch (g_cur) {
        case 0:
            g_langSetting = (g_langSetting + (left ? 2 : 1)) % 3;
            applyLanguage();
            save();
            break;
        case 1:
            if (g_online) {
                setOnline(false);
                toast(L("Internet aus: ab dem nächsten Start ganz offline", "Internet off: fully offline from the next start"));
            } else if (askOnline([] { drawPage(); })) {
                setOnline(true);
            }
            break;
        case 2:
            g_autoCheck = !g_autoCheck;
            save();
            break;
        case 3:
            if (g_up == (int)Up::Newer) install();
            else if (!g_online) toast(L("Internet ist aus (zweite Zeile)", "Internet is off (second row)"));
            else if (!g_dl.online()) toast(L("Kein Internet", "No internet"));
            else checkInBackground();
            break;
        case 4: {
            if (!g_online) {
                toast(L("Internet ist aus", "Internet is off"));
                break;
            }
            const int c = choose(L("Bilder neu laden?", "Reload pictures?"),
                                 {L("Die Bilder werden gelöscht und in voller Größe neu geladen.", "The pictures are deleted and loaded again at full size.")},
                                 {L("Neu laden", "Reload"), L("Abbrechen", "Cancel")}, [] { drawPage(); });
            if (c == 0) {
                int n = 0;
                for (const std::string& f : listDir(kImgDir, false))
                    if (f.size() > 4 && f.compare(f.size() - 4, 4, ".png") == 0 && remove((std::string(kImgDir) + "/" + f).c_str()) == 0) n++;
                g_pics.reset();
                for (const Owned& o : g_owned) g_dl.want(o.id);
                toast(std::to_string(n) + L(" Bilder gelöscht, werden neu geladen", " pictures deleted, loading again"));
            }
            break;
        }
        case 5: {
            if (!app::g_fpsModule) {
                const int c = choose(L("FPS-Zähler im Modul einschalten?", "Switch on the FPS counter in the module?"),
                                     {L("Für Spiele, an die sich das Modul selbst anhängt (Switch-1-Spiele; Switch-2-Spiele mit attach = 0).", "For games the module attaches itself to (Switch 1 games; Switch 2 games with attach = 0)."),
                                      L("Es bringt kaiHENs FPS-Zähler (subsdk_fps) mit: NX2 Monitor und Sky-OC zeigen dann FPS und CPU-Last.", "It brings kaiHEN's FPS counter (subsdk_fps): NX2 Monitor and Sky-OC then show FPS and CPU load."),
                                      L("WARNUNG: Experimentell, hängt sich in die Grafik des Spiels. Stürzt ein Spiel ab: wieder ausschalten.", "WARNING: experimental, hooks the game's graphics. If a game crashes: switch it off again.")},
                                     {L("Einschalten", "Switch on"), L("Abbrechen", "Cancel")}, [] { drawPage(); });
                if (c != 0) break;
            }
            app::g_fpsModule = !app::g_fpsModule;
            save();
            const int n = games::switchFpsBuild([] { drawPage(); });
            toast(std::string(app::g_fpsModule ? L("FPS-Zähler an", "FPS counter on") : L("FPS-Zähler aus", "FPS counter off")) +
                  (n ? ", " + std::to_string(n) + L(" Spiele umgestellt", " games switched") : ""));
            break;
        }
        case 6: {
            // the owner: one of the console's Miis, or removed
            const auto miis = consoleMiis();
            std::vector<std::string> opts;
            for (size_t i = 0; i < miis.size() && i < 7; i++) opts.push_back(miiName(miis[i]));
            const bool has = exists(kOwnerMii);
            if (has) opts.push_back(L("Besitzer entfernen", "Remove the owner"));
            opts.push_back(L("Abbrechen", "Cancel"));
            std::vector<std::string> lines = {
                L("Der Besitzer aller virtuellen amiibo ohne eigenes Mii. Spiele wie Kirby Air Riders verlangen einen.",
                  "The owner of every virtual amiibo without a Mii of its own. Games like Kirby Air Riders need one.")};
            if (miis.empty())
                lines.push_back(L("Keine Miis auf der Konsole gefunden: lege eins im Mii-Editor an, oder scanne ein registriertes amiibo.",
                                  "No Miis found on the console: make one in the Mii editor, or scan a registered amiibo."));
            const int c = choose(L("Besitzer wählen", "Choose the owner"), lines, opts, [] { drawPage(); });
            if (c >= 0 && c < (int)std::min<size_t>(miis.size(), 7)) {
                mkdir("sdmc:/config", 0777);
                mkdir(kCfgDir, 0777);
                if (writeAll(kOwnerMii, &miis[c], sizeof(miis[c])))
                    toast(std::string(L("Besitzer: ", "Owner: ")) + miiName(miis[c]));
            } else if (has && c == (int)std::min<size_t>(miis.size(), 7)) {
                if (remove(kOwnerMii) == 0) toast(L("Besitzer entfernt", "Owner removed"));
            }
            break;
        }
        case 7:
            g_r.showFps = !g_r.showFps;
            save();
            break;
        case 8:
            if (!g_online) toast(L("Internet ist aus (zweite Zeile)", "Internet is off (second row)"));
            else if (!g_dl.online()) toast(L("Kein Internet", "No internet"));
            else updateDb();
            break;
        default: g_quit = true; break;
    }
}

}  // namespace app::settings
