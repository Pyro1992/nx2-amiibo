// Tab "Spiele": the list of installed games and the module switch (logic in tab_games_logic.hpp).
#pragma once
#include "tab_games_logic.hpp"

namespace app::games {

constexpr int kRows = 5, kRowH = 88, kListX = 24, kListY = kContentY - 6, kListW = 820;
constexpr int kPanelX = kListX + kListW + 26;


inline void drawIcon(const Game& g, int x, int y, int s) {
    if (g.icon.ok()) {
        g_r.image(g.icon, x, y, s, s);
    } else {
        g_r.rect(x, y, s, s, cGrey, 12);
        g_r.textCentered(g.name.substr(0, 1), x + s / 2, y + s / 2 - s / 5, s * 2 / 5, cDim);
    }
}

inline void systemBadge(const Game& g, int& x, int y) {
    x += badge(isSwitch2(g.appId) ? "Switch 2" : "Switch 1", x, y, isSwitch2(g.appId) ? rgba(200, 40, 50) : rgba(90, 96, 118), 13) + 8;
}

void draw() {
    int on = 0;
    for (auto& g : g_games) on += g.st != St::Off;
    drawHeader(std::to_string(g_games.size()) + " Spiele, Modul in " + std::to_string(on));
    const uint32_t acc = cTabColour[3];
    for (int r = 0; r < kRows; r++) {
        const int vi = g_scroll + r;
        if (vi >= (int)g_view.size()) break;
        const Game& g = g_games[g_view[vi]];
        const int y = kListY + r * (kRowH + 10);
        const bool cur = vi == g_cursor;
        if (cur) g_r.rect(kListX - 4, y - 4, kListW + 8, kRowH + 8, acc, 20);
        g_r.rect(kListX, y, kListW, kRowH, cur ? cCardHi : cCard, 16);
        drawIcon(g, kListX + 12, y + 10, 68);
        g_r.text(g.name, kListX + 96, y + 14, 23, cText, kListW - 260);
        int sx = kListX + 96;
        systemBadge(g, sx, y + 50);
        if (g.amiibo >= 0) sx += badge("amiibo", sx, y + 50, rgba(30, 120, 200), 13) + 8;
        if (!g.foreign.empty()) badge("anderes Modul", sx, y + 50, rgba(120, 90, 30), 13);
        const char* st = g.st == St::On ? "An" : g.st == St::Update ? "Update" : "Aus";
        const uint32_t sc = g.st == St::On ? cGreen : g.st == St::Update ? cYellow : cGrey;
        const int w = g_r.textWidth(st, 18) + 34;
        g_r.rect(kListX + kListW - 18 - w, y + 26, w, 36, sc, 18);
        g_r.textCentered(st, kListX + kListW - 18 - w / 2, y + 33, 18, rgba(255, 255, 255));
    }
    if (g_view.empty())
        g_r.textCentered(g_filter == 2 ? "Noch in keinem Spiel installiert" : g_filter == 0 ? "Keine amiibo-Spiele gefunden (" + std::string(kX) + ": alle zeigen)" : "Keine Spiele gefunden",
                         kListX + kListW / 2, kContentY + 160, 22, cDim);
    scrollbar(kListX + kListW + 10, kListY, kRows * (kRowH + 10) - 10, g_scroll, kRows, (int)g_view.size());

    const int px = kPanelX, pw = gfx::W - kPanelX - 24, py = kListY, ph = kContentH + 6;
    g_r.rect(px, py, pw, ph, alpha(cPanel, 235), 20);
    if (!g_view.empty()) {
        const Game& g = g_games[g_view[g_cursor]];
        drawIcon(g, px + (pw - 150) / 2, py + 18, 150);
        g_r.textCentered(g.name, px + pw / 2, py + 180, 21, cText, pw - 30);
        int ty = py + 222;
        auto row = [&](const char* k, const std::string& v) {
            g_r.text(k, px + 18, ty, 16, cDim);
            g_r.text(v, px + 112, ty, 16, cText, pw - 128);
            ty += 26;
        };
        char id[40];
        std::snprintf(id, sizeof(id), "%016lX", g.appId);
        row("System", isSwitch2(g.appId) ? "Switch 2" : "Switch 1");
        row("Titel-ID", id);
        row("amiibo", g.amiibo > 0 ? "ja, " + std::to_string(g.amiibo) + " Figuren" : g.amiibo == 0 ? "ja" : "nicht in der Liste");
        row("Modul", g.ourSlot >= 0 ? "subsdk" + std::to_string(g.ourSlot) + (g.st == St::Update ? " (alt)" : "") : "-");
        row("Variante", g.selfAttach ? "hängt sich selbst an" : "über kaiHEN attach");
        std::string f;
        for (int sl : g.foreign) f += (f.empty() ? "subsdk" : ", subsdk") + std::to_string(sl);
        row("Andere", f.empty() ? "-" : f);
        if (!g.backup.empty()) row("Gesichert", g.backup);
        ty += 6;
        const std::string hint = std::string(kA) + (g.st == St::Off ? " Modul installieren" : g.st == St::Update ? " Modul aktualisieren" : " Modul entfernen");
        g_r.textCentered(hint, px + pw / 2, ty, 18, acc);
        g_r.textCentered("Wirkt beim nächsten Spielstart", px + pw / 2, ty + 26, 14, cDim);
    }
    drawFooter(std::string(kA) + " An / Aus   " + kX + (g_filter == 0 ? " Zeigen: amiibo-Spiele   " : g_filter == 1 ? " Zeigen: alle   " : " Zeigen: aktive   ") + kY +
               " Alle aktualisieren");
}

inline bool g_loaded = false, g_ns = false;

inline void ensureLoaded() {
    if (g_loaded) return;
    g_loaded = true;
    g_ns = R_SUCCEEDED(nsInitialize());
    if (g_ns) loadGames();
    else toast("ns nicht erreichbar: keine Spieleliste");
    rebuildView();
}

inline void input(u64 down, u64 step) {
    if (!g_view.empty()) {
        if (step & HidNpadButton_AnyUp) g_cursor--;
        if (step & HidNpadButton_AnyDown) g_cursor++;
        if (step & HidNpadButton_AnyLeft) g_cursor -= kRows;
        if (step & HidNpadButton_AnyRight) g_cursor += kRows;
        g_cursor = std::clamp(g_cursor, 0, (int)g_view.size() - 1);
        if (g_cursor < g_scroll) g_scroll = g_cursor;
        if (g_cursor >= g_scroll + kRows) g_scroll = g_cursor - kRows + 1;
    }
    if ((down & HidNpadButton_A) && !g_view.empty()) {
        toggle(g_games[g_view[g_cursor]]);
        if (g_filter == 2) rebuildView();
    }
    if (down & HidNpadButton_X) {
        g_filter = (g_filter + 1) % 3;
        g_cursor = g_scroll = 0;
        rebuildView();
    }
    if (down & HidNpadButton_Y) updateAll();
}

inline void exit() {
    if (g_ns) nsExit();
}

}  // namespace app::games
