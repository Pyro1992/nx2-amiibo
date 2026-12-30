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
    drawHeader(std::to_string(g_games.size()) + (g_global != St::Off ? std::string(L(" Spiele, ein Modul für alle", " games, one module for all")) + (on ? L(", noch pro Spiel: ", ", still per game: ") + std::to_string(on) : "") + (g_global == St::Update ? " (Update: Y)" : "") : L(" Spiele, Modul in ", " games, module in ") + std::to_string(on)));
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
        if (!g.foreign.empty()) badge(L("anderes Modul", "other module"), sx, y + 50, rgba(120, 90, 30), 13);
        const bool viaGlobal = g_global != St::Off && g.st == St::Off;
        const bool globalOff = viaGlobal && isExcluded(g.appId);
        const char* st = globalOff ? L("Global aus", "Global off") : viaGlobal ? "Global" : g_global != St::Off ? L("Pro Spiel", "Per game") : g.st == St::On ? L("An", "On") : g.st == St::Update ? "Update" : L("Aus", "Off");
        const uint32_t sc = globalOff ? cGrey : viaGlobal ? cTabColour[3] : g_global != St::Off ? cYellow : g.st == St::On ? cGreen : g.st == St::Update ? cYellow : cGrey;
        const int w = g_r.textWidth(st, 18) + 34;
        g_r.rect(kListX + kListW - 18 - w, y + 26, w, 36, sc, 18);
        g_r.textCentered(st, kListX + kListW - 18 - w / 2, y + 33, 18, rgba(255, 255, 255));
    }
    if (g_view.empty())
        g_r.textCentered(g_filter == 2 ? L("Noch in keinem Spiel installiert", "Not installed in any game yet") : g_filter == 0 ? L("Keine amiibo-Spiele gefunden (", "No amiibo games found (") + std::string(kX) + L(": alle zeigen)", ": show all)") : L("Keine Spiele gefunden", "No games found"),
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
        row(L("Titel-ID", "Title ID"), id);
        row("amiibo", g.amiibo > 0 ? L("ja, ", "yes, ") + std::to_string(g.amiibo) + L(" Figuren", " figures") : g.amiibo == 0 ? L("ja", "yes") : L("nicht in der Liste", "not in the list"));
        row(L("Modul", "Module"), g.ourSlot >= 0 ? "subsdk" + std::to_string(g.ourSlot) + (g.st == St::Update ? L(" (alt)", " (old)") : "") : "-");
        row(L("Variante", "Variant"), g_global != St::Off && g.ourSlot < 0 ? (isExcluded(g.appId) ? L("global ausgenommen", "excluded from global") : L("global, für alle Spiele", "global, for all games")) : !g.selfAttach ? L("über kaiHEN attach", "through kaiHEN attach")
                                      : g_fpsModule ? L("hängt sich selbst an + FPS", "attaches itself + FPS")
                                                    : L("hängt sich selbst an", "attaches itself"));
        std::string f;
        for (int sl : g.foreign) f += (f.empty() ? "subsdk" : ", subsdk") + std::to_string(sl);
        row(L("Andere", "Others"), f.empty() ? "-" : f);
        if (!g.backup.empty()) row(L("Gesichert", "Backup"), g.backup);
        ty += 6;
        const std::string hint = g_global != St::Off ? (g.ourSlot < 0 ? (isExcluded(g.appId) ? std::string(kMinus) + L(" Global wieder hinzufügen", " Add global back") : std::string(kMinus) + L(" Global für dieses Spiel aus", " Remove global for this game")) : std::string(kA) + L(" Auf global umstellen", " Move to global")) : std::string(kA) + (g.st == St::Off ? L(" Modul installieren", " Install module") : g.st == St::Update ? L(" Modul aktualisieren", " Update module") : L(" Modul entfernen", " Remove module"));
        g_r.textCentered(hint, px + pw / 2, ty, 18, acc);
        g_r.textCentered(L("Wirkt beim nächsten Spielstart", "Takes effect the next time the game starts"), px + pw / 2, ty + 26, 14, cDim);
    }
    drawFooter(std::string(kA) + L(" An / Aus   ", " On / Off   ") + kX + (g_filter == 0 ? L(" Zeigen: amiibo-Spiele   ", " Show: amiibo games   ") : g_filter == 1 ? L(" Zeigen: alle   ", " Show: all   ") : L(" Zeigen: aktive   ", " Show: active   ")) + kY +
               L(" Alle aktualisieren   ", " Update all   ") + kMinus + L(" Alle Spiele", " All games"));
}

inline bool g_loaded = false, g_ns = false;

inline void ensureLoaded() {
    if (g_loaded) return;
    g_loaded = true;
    g_ns = R_SUCCEEDED(nsInitialize());
    scanGlobal();
    scanExcluded();
    if (g_ns) loadGames();
    else toast(L("ns nicht erreichbar: keine Spieleliste", "ns not reachable: no game list"));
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
    if ((down & HidNpadButton_Minus) && g_ns) {
        modeMenu(g_view.empty() ? nullptr : &g_games[g_view[g_cursor]]);
        rebuildView();
    }
}

inline void exit() {
    if (g_ns) nsExit();
}

}  // namespace app::games
