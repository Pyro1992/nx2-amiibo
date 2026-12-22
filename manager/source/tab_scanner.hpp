// Tab "Scannen": reads real amiibo with the controller's NFC reader and keeps each as an emuiibo virtual amiibo,
// with its owner's Mii and the game's save area (nfp:dbg GetAll, else nfp:sys admin info, else nfp:user).
#pragma once
#include "common.hpp"

namespace app::scanner {

struct Scanned {
    u64 id = 0;
    std::string name, dir;
    bool area = false, mii = false;
};

inline bool g_init = false, g_have = false, g_detecting = false;
inline NfpServiceType g_service = NfpServiceType_User;
inline NfcDeviceHandle g_dev{};
inline u64 g_next = 0, g_busyUntil = 0;
inline std::string g_state = L("NFC wird gestartet ...", "Starting NFC ...");
inline std::vector<Scanned> g_done;     // this session, newest first
inline u8 g_lastUid[10]{};

inline const char* serviceName() {
    return g_service == NfpServiceType_Debug ? "nfp:dbg" : g_service == NfpServiceType_System ? "nfp:sys" : "nfp:user";
}

inline void start() {
    if (g_init) return;
    for (NfpServiceType t : {NfpServiceType_Debug, NfpServiceType_System, NfpServiceType_User})
        if (R_SUCCEEDED(nfpInitialize(t))) {
            g_service = t;
            g_init = true;
            break;
        }
    g_state = g_init ? L("Controller mit NFC wird gesucht ...", "Looking for a controller with NFC ...") : L("Der amiibo-Dienst ist nicht erreichbar", "The amiibo service cannot be reached");
}

inline void stop() {
    if (g_detecting) nfpStopDetection(&g_dev);
    g_detecting = false;
    if (g_init) nfpExit();
    g_init = g_have = false;
}

/// Reads the tag on the reader and saves it; "" or an error text
inline std::string readAndSave(Scanned& out) {
    Result rc = nfpMount(&g_dev, NfpDeviceType_Amiibo, NfpMountTarget_All);
    if (R_FAILED(rc)) rc = nfpMount(&g_dev, NfpDeviceType_Amiibo, NfpMountTarget_Rom);
    if (R_FAILED(rc)) return L("Konnte das amiibo nicht lesen (bitte ruhig halten)", "Could not read the amiibo (hold it still)");
    NfpTagInfo tag{};
    NfpModelInfo model{};
    NfpCommonInfo common{};
    NfpRegisterInfo reg{};
    nfpGetTagInfo(&g_dev, &tag);
    if (R_FAILED(nfpGetModelInfo(&g_dev, &model))) {
        nfpUnmount(&g_dev);
        return L("Kein amiibo erkannt", "No amiibo detected");
    }
    nfpGetCommonInfo(&g_dev, &common);
    const bool hasReg = R_SUCCEEDED(nfpGetRegisterInfo(&g_dev, &reg));
    static u8 area[0xD8];
    size_t areaSize = 0;
    u32 access = 0;
    u64 program = 0;
    if (g_service == NfpServiceType_Debug) {
        static NfpData all;
        std::memset(&all, 0, sizeof(all));
        if (R_SUCCEEDED(nfpGetAll(&g_dev, &all)) && (all.flags & NfpAmiiboFlag_ApplicationAreaExists)) {
            access = all.access_id;
            program = all.application_id;
            std::memcpy(area, all.application_area, sizeof(area));
            areaSize = sizeof(area);
        }
    } else if (g_service == NfpServiceType_System) {
        NfpAdminInfo admin{};
        if (R_SUCCEEDED(nfpGetAdminInfo(&g_dev, &admin)) && admin.access_id) {
            access = admin.access_id;
            program = admin.application_id;
        }
    }
    if (!areaSize && access && R_SUCCEEDED(nfpOpenApplicationArea(&g_dev, access))) {
        u32 got = 0;
        if (R_SUCCEEDED(nfpGetApplicationArea(&g_dev, area, sizeof(area), &got))) areaSize = got ? got : sizeof(area);
    }
    nfpUnmount(&g_dev);

    if (std::memcmp(g_lastUid, tag.uid.uid, 10) == 0) return L("Dieses amiibo wurde gerade schon gespeichert", "This amiibo was just saved already");

    const u8* c = model.character_id;
    // A format 3 figure (Kirby Air Riders) reports its variant + 0x20; the database id has the plain
    // variant and ends in 03
    const bool f3 = model.series_id == 0x1E && (c[2] & 0x20);
    const u8 variant = f3 ? (u8)(c[2] & ~0x20) : c[2];
    const u64 id = ((u64)(((u32)c[0] << 24) | ((u32)c[1] << 16) | ((u32)variant << 8) | model.nfp_type) << 32) |
                   (((u32)model.numbering_id << 16) | ((u32)model.series_id << 8) | (f3 || model.series_id == 0x1E ? 0x03 : 0x02));
    const char* fig = dbName(id);
    char fallback[48];
    std::snprintf(fallback, sizeof(fallback), "amiibo %016llX", (unsigned long long)id);
    std::string name = sanitize(fig ? fig : fallback);
    const std::string nick = hasReg ? sanitize(reg.amiibo_name) : "";
    if (!nick.empty() && nick != name) name += " [" + nick + "]";

    AmiiboFiles f;
    f.id = id;
    f.name = name;
    f.folderName = name;
    f.uidLen = std::min<int>(tag.uid.uid_length, 10);
    std::memcpy(f.uid, tag.uid.uid, f.uidLen);
    f.first = hasReg ? reg.first_write_date : common.last_write_date;
    f.last = common.last_write_date;
    f.writeCounter = common.write_counter;
    f.version = common.version & 0xff;
    if (hasReg) {
        f.mii = &reg.mii;
        f.miiSize = sizeof(reg.mii);
        // the first registered figure scanned becomes the owner of the virtual ones without a Mii
        if (!exists(kOwnerMii)) {
            mkdir("sdmc:/config", 0777);
            mkdir("sdmc:/config/nx2-amiibo", 0777);
            writeAll(kOwnerMii, &reg.mii, sizeof(reg.mii));
        }
    }
    if (areaSize && access) {
        f.area = area;
        f.areaSize = areaSize;
        f.accessId = access;
        f.programId = program;
    }
    const std::string dir = writeAmiibo(f);
    if (dir.empty()) return L("Speichern fehlgeschlagen (SD-Karte?)", "Saving failed (SD card?)");
    std::memcpy(g_lastUid, tag.uid.uid, 10);
    out = {id, name, dir, areaSize > 0, hasReg};
    g_dl.want(id);
    return "";
}

inline void draw();

/// Runs while the tab is open: finds the reader, waits for a tag, reads it
inline void poll() {
    if (!g_init) return;
    const u64 now = nowMs();
    if (now < g_next || now < g_busyUntil) return;
    g_next = now + 250;
    if (!g_have) {
        s32 total = 0;
        if (R_SUCCEEDED(nfpListDevices(&total, &g_dev, 1)) && total > 0) {
            g_have = true;
        } else {
            g_state = L("Kein NFC-Leser: rechten Joy-Con oder Pro Controller verbinden", "No NFC reader: connect the right Joy-Con or a Pro Controller");
            return;
        }
    }
    if (!g_detecting) {
        if (R_FAILED(nfpStartDetection(&g_dev))) {
            g_have = false;
            return;
        }
        g_detecting = true;
    }
    g_state = "Bereit";
    NfpDeviceState st;
    if (R_SUCCEEDED(nfpGetDeviceState(&g_dev, &st)) && st == NfpDeviceState_TagFound) {
        g_state = L("Wird gelesen ...", "Reading ...");
        draw();
        g_r.present();
        Scanned s;
        const std::string err = readAndSave(s);
        nfpStopDetection(&g_dev);
        g_detecting = false;
        g_busyUntil = nowMs() + 1500;   // time to take the figure away
        g_state = err.empty() ? L("Gespeichert: jetzt das nächste amiibo", "Saved: now the next amiibo") : L("Bitte noch einmal auflegen", "Please place it again");
        if (err.empty()) {
            g_done.insert(g_done.begin(), s);
            scanOwned();
            toast(s.name + L(" gespeichert", " saved") + (s.area ? L(" (mit Spielstand)", " (with save data)") : ""));
        } else {
            toast(err);
        }
    }
}

inline void draw() {
    drawHeader(g_init ? std::string(L("Dienst: ", "Service: ")) + serviceName() : "");
    const uint32_t acc = cTabColour[2];
    // the reader
    const int lx = 24, lw = 560, ly = kContentY - 6, lh = kContentH + 6;
    g_r.rect(lx, ly, lw, lh, alpha(cPanel, 235), 20);
    const int cx = lx + lw / 2, cy = ly + 200;
    const bool ready = g_state == "Bereit";
    if (ready) {
        // three rings moving outwards
        const float t = (float)(nowMs() % 1800) / 1800.0f;
        for (int k = 0; k < 3; k++) {
            const float f = std::fmod(t + k / 3.0f, 1.0f);
            g_r.ring(cx, cy, 70 + (int)(f * 90), 4, alpha(acc, (uint8_t)((1 - f) * 200)));
        }
    }
    g_r.circle(cx, cy, 66, ready ? acc : cGrey);
    g_r.circle(cx, cy, 52, mix(ready ? acc : cGrey, rgba(255, 255, 255), 0.18f));
    g_r.textCentered("NFC", cx, cy - 16, 28, rgba(255, 255, 255));
    if (ready) {
        g_r.textCentered(L("amiibo auflegen", "Place an amiibo"), cx, ly + 330, 28, cText);
        g_r.textCentered(L("Auf den rechten Stick (Joy-Con) oder das NFC-Feld", "Hold it on the right stick (Joy-Con) or the NFC spot"), cx, ly + 372, 17, cDim, lw - 40);
        g_r.textCentered(L("des Pro Controllers halten, bis es piept.", "of the Pro Controller until it beeps."), cx, ly + 396, 17, cDim, lw - 40);
    } else {
        g_r.textCentered(g_state, cx, ly + 340, 22, cText, lw - 40);
    }
    g_r.textCentered(L("Gespeichert wird nach sdmc:/emuiibo/amiibo/<Serie>/", "Saved to sdmc:/emuiibo/amiibo/<series>/"), cx, ly + lh - 40, 15, cFaint, lw - 40);

    // this session's scans
    const int rx = lx + lw + 20, rw = gfx::W - rx - 24;
    g_r.rect(rx, ly, rw, lh, alpha(cPanel, 235), 20);
    g_r.text(L("Eingelesen", "Scanned"), rx + 22, ly + 18, 22, cText);
    g_r.text(std::to_string(g_done.size()), rx + rw - 22 - g_r.textWidth(std::to_string(g_done.size()), 22), ly + 18, 22, acc);
    if (g_done.empty()) {
        g_r.textCentered(L("Noch nichts in dieser Sitzung", "Nothing in this session yet"), rx + rw / 2, ly + 200, 18, cDim);
        g_r.textCentered(L("Der Spielstand auf der Figur wird mitgesichert.", "The save data on the figure is kept too."), rx + rw / 2, ly + 232, 16, cFaint, rw - 40);
    }
    for (int i = 0; i < (int)g_done.size() && i < 5; i++) {
        const Scanned& s = g_done[i];
        const int y = ly + 64 + i * 86;
        g_r.rect(rx + 16, y, rw - 32, 76, i == 0 ? cCardHi : cCard, 14);
        plate(g_pics.get(s.id, s.dir), s.name, rx + 54, y + 38, 30, acc);
        g_r.text(s.name, rx + 98, y + 12, 19, cText, rw - 140);
        int bx = rx + 98;
        bx += badge(seriesName(seriesOf(s.id)), bx, y + 42, cFaint, 12) + 8;
        if (s.area) bx += badge(L("Spielstand", "Save data"), bx, y + 42, cGreen, 12) + 8;
        if (s.mii) badge("Mii", bx, y + 42, cFaint, 12);
    }
    drawFooter(g_init ? L("amiibo auflegen: wird automatisch gespeichert", "Place an amiibo: it is saved automatically") : L("Der amiibo-Dienst fehlt: Scannen geht hier nicht", "No amiibo service: scanning does not work here"));
}

}  // namespace app::scanner
