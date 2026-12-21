// Tab "Sammlung": every virtual amiibo on the SD card (sdmc:/emuiibo/amiibo), as cards with pictures, by series.
#pragma once
#include "common.hpp"

namespace app::collection {

constexpr int kCols = 5, kRows = 3, kCardW = 158, kCardH = 158, kGap = 14, kGridX = 24;
constexpr int kPanelX = kGridX + kCols * kCardW + (kCols - 1) * kGap + 26;

inline int g_cur = 0, g_first = 0;
inline int g_group = -1;                 // -1 all, else an index into g_groups
inline std::vector<std::string> g_groups;
inline std::vector<int> g_view;
inline bool g_wantShow = false;   // A: open the showcase (tab_showcase.hpp)

inline void rebuild() {
    g_groups.clear();
    for (const Owned& o : g_owned)
        if (std::find(g_groups.begin(), g_groups.end(), o.group) == g_groups.end()) g_groups.push_back(o.group);
    if (g_group >= (int)g_groups.size()) g_group = -1;
    g_view.clear();
    for (int i = 0; i < (int)g_owned.size(); i++)
        if (g_group < 0 || g_owned[i].group == g_groups[g_group]) g_view.push_back(i);
    g_cur = std::min(g_cur, std::max(0, (int)g_view.size() - 1));
    g_first = std::min(g_first, g_cur / kCols);
}

inline std::string groupLabel(const std::string& g) { return g.empty() ? L("Eigene", "Own") : g; }

inline void draw() {
    const std::string count = std::to_string(g_owned.size()) + L(" amiibo auf der SD-Karte", " amiibo on the SD card");
    drawHeader(count);
    const uint32_t acc = cTabColour[0];
    // filter line
    const std::string filter = g_group < 0 ? L("Alle Serien", "All series") : groupLabel(g_groups[g_group]);
    g_r.text(std::string(kZL) + "  " + filter + "  " + kZR, kGridX, kContentY - 4, 18, cDim);
    if (g_view.empty()) {
        g_r.rect(kGridX, kContentY + 30, kPanelX - kGridX - 26, 300, alpha(cPanel, 200), 20);
        g_r.textCentered(L("Noch keine amiibo", "No amiibo yet"), (kGridX + kPanelX - 26) / 2, kContentY + 120, 28, cText);
        g_r.textCentered(L("Im Reiter Generator erzeugen oder im Reiter Scannen einlesen", "Create some in Generator or scan them in Scan"), (kGridX + kPanelX - 26) / 2, kContentY + 170, 18, cDim);
    }
    const int gy = kContentY + 28;
    for (int r = 0; r < kRows; r++)
        for (int c = 0; c < kCols; c++) {
            const int vi = (g_first + r) * kCols + c;
            if (vi >= (int)g_view.size()) break;
            const Owned& o = g_owned[g_view[vi]];
            const int x = kGridX + c * (kCardW + kGap), y = gy + r * (kCardH + 12);
            const std::string sub = o.group.empty() ? L("Eigene", "Own") : o.group;
            std::string tag;
            uint32_t tc = 0;
            if (o.area) {
                tag = L("Spielstand", "Save data");
                tc = cGreen;
            }
            card(x, y, kCardW, kCardH - 8, vi == g_cur, false, g_pics.get(o.id, o.dir), o.name, sub, acc, tag, tc);
        }
    scrollbar(kPanelX - 16, gy, kRows * (kCardH + 12) - 12, g_first, kRows, ((int)g_view.size() + kCols - 1) / kCols);

    // details
    const int px = kPanelX, pw = gfx::W - kPanelX - 24, py = kContentY - 6, ph = kContentH + 6;
    g_r.rect(px, py, pw, ph, alpha(cPanel, 235), 20);
    if (!g_view.empty()) {
        const Owned& o = g_owned[g_view[g_cur]];
        g_r.circle(px + pw / 2, py + 104, 86, mix(cCard, acc, 0.18f));
        if (const gfx::Image* im = g_pics.get(o.id, o.dir)) g_r.image(*im, px + pw / 2 - 72, py + 32, 144, 144);
        g_r.textCentered(o.name, px + pw / 2, py + 204, 22, cText, pw - 30);
        const char* fig = dbName(o.id);
        g_r.textCentered(fig ? fig : L("Unbekannte Figur", "Unknown figure"), px + pw / 2, py + 234, 16, cDim, pw - 30);
        int ty = py + 274;
        auto row = [&](const char* k, const std::string& v) {
            g_r.text(k, px + 20, ty, 16, cDim);
            g_r.text(v, px + 128, ty, 16, cText, pw - 145);
            ty += 27;
        };
        row(L("Serie", "Series"), seriesName(seriesOf(o.id)));
        row(L("Ordner", "Folder"), groupLabel(o.group));
        row("UID", o.uid.empty() ? "-" : o.uid);
        row(L("Spielstand", "Save data"), o.area ? L("vorhanden", "owned") : L("keiner", "none"));
        row(L("Besitzer-Mii", "Owner Mii"), o.mii ? L("ja", "yes") : L("nein", "no"));
        ty += 8;
        g_r.textCentered(std::string(kY) + L(" Löschen", " Delete"), px + pw / 2, ty, 18, cRed);
    }
    std::string hints = std::string(kA) + L(" Vitrine   ", " Showcase   ") + kZL + kZR + L(" Serie   ", " Series   ") + kY + L(" Löschen   ", " Delete   ") + kX + L(" Bilder laden   ", " Load pictures   ") + kMinus + L(" Neu einlesen", " Rescan");
    if (g_dl.pending()) hints += "   (" + std::to_string(g_dl.pending()) + L(" Bilder werden geladen)", " pictures loading)");
    drawFooter(hints);
}

inline void input(u64 down, u64 step) {
    gridMove(g_cur, g_first, (int)g_view.size(), kCols, kRows, step);
    if (down & (HidNpadButton_ZL | HidNpadButton_ZR)) {
        const int n = (int)g_groups.size() + 1;
        g_group = ((g_group + 1 + ((down & HidNpadButton_ZR) ? 1 : n - 1)) % n) - 1;
        g_cur = g_first = 0;
        rebuild();
    }
    if ((down & HidNpadButton_A) && !g_view.empty()) g_wantShow = true;
    if (down & HidNpadButton_Minus) {
        scanOwned();
        rebuild();
        toast(std::to_string(g_owned.size()) + L(" amiibo gefunden", " amiibo found"));
    }
    if (down & HidNpadButton_X) {
        if (!g_allowOnline) {
            toast(L("Internet ist aus: in den Einstellungen (+) einschalten", "Internet is off: switch it on in the settings (+)"));
        } else if (!g_dl.online()) {
            toast(L("Kein Internet: Bilder können nicht geladen werden", "No internet: pictures cannot be loaded"));
        } else {
            int n = 0;
            for (const Owned& o : g_owned)
                if (!exists(o.dir + "/amiibo.png") && !exists(std::string(kImgDir) + "/" + idString(o.id) + ".png")) {
                    g_dl.want(o.id);
                    n++;
                }
            toast(n ? std::to_string(n) + L(" Bilder werden geladen", " pictures loading") : L("Alle Bilder sind schon da", "All pictures are already there"));
        }
    }
    if ((down & HidNpadButton_Y) && !g_view.empty()) {
        const Owned o = g_owned[g_view[g_cur]];
        const int c = choose(L("amiibo löschen?", "Delete amiibo?"), {o.name, L("Der Ordner wird mit Spielstand und Mii von der SD-Karte gelöscht.", "The folder is deleted from the SD card with its save data and Mii.")},
                             {L("Löschen", "Delete"), L("Behalten", "Keep")}, [] { draw(); });
        if (c == 0) {
            if (removeTree(o.dir)) {
                // an empty series folder goes too
                if (!o.group.empty()) rmdir((std::string(kAmiiboDir) + "/" + o.group).c_str());
                scanOwned();
                rebuild();
                toast(o.name + L(" gelöscht", " deleted"));
            } else {
                toast(L("Löschen fehlgeschlagen", "Delete failed"));
            }
        }
    }
}

}  // namespace app::collection
