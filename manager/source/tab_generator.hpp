// Tab "Generator": every amiibo of the database (N3evin/AmiiboAPI, MIT) as cards; picked ones become emuiibo virtual
// amiibo (amiibo.json etc. with a random tag UID, no Nintendo data).
#pragma once
#include "common.hpp"

namespace app::generator {

constexpr int kCols = 5, kRows = 3, kCardW = 158, kCardH = 158, kGap = 14, kGridX = 24;
constexpr int kPanelX = kGridX + kCols * kCardW + (kCols - 1) * kGap + 26;

inline int g_cur = 0, g_first = 0;
inline int g_series = -1;                // -1 all, else an index into kAmiiboSeries
inline bool g_hideOwned = false;
inline std::vector<int> g_view;          // indexes into kAmiiboNames
inline std::set<int> g_picked;

inline void rebuild() {
    g_view.clear();
    for (int i = 0; i < kDbCount; i++) {
        const u64 id = kAmiiboNames[i].id;
        if (g_series >= 0 && seriesOf(id) != kAmiiboSeries[g_series].id) continue;
        if (g_hideOwned && g_ownedIds.count(id)) continue;
        g_view.push_back(i);
    }
    g_cur = std::min(g_cur, std::max(0, (int)g_view.size() - 1));
    g_first = std::min(g_first, g_cur / kCols);
}

inline int countIn(int series) {
    int n = 0;
    for (int i = 0; i < kDbCount; i++)
        if (series < 0 || seriesOf(kAmiiboNames[i].id) == kAmiiboSeries[series].id) n++;
    return n;
}

inline void draw() {
    drawHeader(std::to_string(kDbCount) + L(" amiibo in der Datenbank", " amiibo in the database"));
    const uint32_t acc = cTabColour[1];
    const std::string filter = g_series < 0 ? L("Alle Serien", "All series") : kAmiiboSeries[g_series].name;
    g_r.text(std::string(kZL) + "  " + filter + "  " + kZR, kGridX, kContentY - 4, 18, cDim);
    if (g_hideOwned) badge(L("ohne vorhandene", "without owned"), kGridX + g_r.textWidth(std::string(kZL) + "  " + filter + "  " + kZR, 18) + 14, kContentY - 6, cFaint, 13);
    const int gy = kContentY + 28;
    for (int r = 0; r < kRows; r++)
        for (int c = 0; c < kCols; c++) {
            const int vi = (g_first + r) * kCols + c;
            if (vi >= (int)g_view.size()) break;
            const AmiiboName& a = kAmiiboNames[g_view[vi]];
            const int x = kGridX + c * (kCardW + kGap), y = gy + r * (kCardH + 12);
            const bool have = g_ownedIds.count(a.id) > 0;
            card(x, y, kCardW, kCardH - 8, vi == g_cur, g_picked.count(g_view[vi]) > 0, g_pics.get(a.id), a.name,
                 seriesName(seriesOf(a.id)), acc, have ? L("vorhanden", "owned") : "", cFaint);
        }
    if (g_view.empty()) g_r.textCentered(L("Hier ist alles schon vorhanden", "You already have all of these"), (kGridX + kPanelX) / 2, kContentY + 160, 22, cDim);
    scrollbar(kPanelX - 16, gy, kRows * (kCardH + 12) - 12, g_first, kRows, ((int)g_view.size() + kCols - 1) / kCols);

    const int px = kPanelX, pw = gfx::W - kPanelX - 24, py = kContentY - 6, ph = kContentH + 6;
    g_r.rect(px, py, pw, ph, alpha(cPanel, 235), 20);
    if (!g_view.empty()) {
        const AmiiboName& a = kAmiiboNames[g_view[g_cur]];
        g_r.circle(px + pw / 2, py + 104, 86, mix(cCard, acc, 0.18f));
        if (const gfx::Image* im = g_pics.get(a.id)) g_r.image(*im, px + pw / 2 - 72, py + 32, 144, 144);
        g_r.textCentered(a.name, px + pw / 2, py + 204, 22, cText, pw - 30);
        g_r.textCentered(seriesName(seriesOf(a.id)), px + pw / 2, py + 234, 16, cDim, pw - 30);
        if (g_ownedIds.count(a.id)) badge(L("schon in der Sammlung", "already in the collection"), px + (pw - g_r.textWidth(L("schon in der Sammlung", "already in the collection"), 13) - 18) / 2, py + 262, cFaint, 13);
    }
    // the pick count
    const int by = py + ph - 150;
    g_r.rect(px + 16, by, pw - 32, 132, cCard, 16);
    g_r.textCentered(std::to_string(g_picked.size()), px + pw / 2, by + 12, 44, g_picked.empty() ? cFaint : acc);
    g_r.textCentered(g_picked.size() == 1 ? L("amiibo ausgewählt", "amiibo selected") : L("amiibo ausgewählt", "amiibo selected"), px + pw / 2, by + 66, 16, cDim);
    g_r.textCentered(std::string(kX) + L(" Erzeugen", " Create"), px + pw / 2, by + 96, 18, g_picked.empty() ? cFaint : cText);

    drawFooter(std::string(kA) + L(" Auswählen   ", " Select   ") + kY + L(" Alle der Serie   ", " Whole series   ") + kX + L(" Erzeugen   ", " Create   ") + kZL + kZR + L(" Serie   ", " Series   ") + kMinus +
               (g_hideOwned ? L(" Vorhandene zeigen", " Show owned") : L(" Vorhandene ausblenden", " Hide owned")));
}

inline void generate() {
    if (g_picked.empty()) {
        toast(L("Erst mit ", "First press ") + std::string(kA) + L(" amiibo auswählen", " to pick amiibo"));
        return;
    }
    int made = 0, failed = 0, i = 0;
    const int total = (int)g_picked.size();
    for (int idx : g_picked) {
        const AmiiboName& a = kAmiiboNames[idx];
        progress(L("amiibo werden erzeugt", "Creating amiibo"), a.name, ++i, total);
        AmiiboFiles f;
        f.id = a.id;
        f.name = a.name;
        f.folderName = sanitize(a.name);
        randomGet(f.uid, 7);
        f.uid[0] = 0x04;   // NTAG215 UIDs start with NXP's 0x04
        f.first = f.last = today();
        if (!writeAmiibo(f).empty()) {
            made++;
            g_dl.want(a.id);
        } else {
            failed++;
        }
    }
    g_picked.clear();
    scanOwned();
    rebuild();
    toast(std::to_string(made) + L(" erzeugt", " created") + (failed ? ", " + std::to_string(failed) + L(" fehlgeschlagen", " failed") : ""));
}

inline void input(u64 down, u64 step) {
    gridMove(g_cur, g_first, (int)g_view.size(), kCols, kRows, step);
    if (down & (HidNpadButton_ZL | HidNpadButton_ZR)) {
        const int n = kSeriesCount + 1;
        // only series with amiibo in the database
        do {
            g_series = ((g_series + 1 + ((down & HidNpadButton_ZR) ? 1 : n - 1)) % n) - 1;
        } while (g_series >= 0 && countIn(g_series) == 0);
        g_cur = g_first = 0;
        rebuild();
    }
    if ((down & HidNpadButton_A) && !g_view.empty()) {
        const int idx = g_view[g_cur];
        if (!g_picked.erase(idx)) g_picked.insert(idx);
    }
    if (down & HidNpadButton_Y) {
        bool all = true;
        for (int idx : g_view) all &= g_picked.count(idx) > 0;
        for (int idx : g_view) {
            if (all) g_picked.erase(idx);
            else g_picked.insert(idx);
        }
    }
    if (down & HidNpadButton_Minus) {
        g_hideOwned = !g_hideOwned;
        g_cur = g_first = 0;
        rebuild();
    }
    if (down & HidNpadButton_X) generate();
}

}  // namespace app::generator
