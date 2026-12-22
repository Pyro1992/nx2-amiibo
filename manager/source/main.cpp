// NX2 Amiibo: one app for the virtual amiibo of the NX2 Amiibo game module.
//   Sammlung   - the virtual amiibo on the SD card (sdmc:/emuiibo/amiibo), with pictures
//   Generator  - new virtual amiibo from the amiibo database
//   Scannen    - real amiibo read with the controller's NFC reader (incl. the game's save)
//   Spiele     - the game module in the installed games (kaiHEN mod folders)
#include <switch.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "common.hpp"
#include "tab_collection.hpp"
#include "tab_generator.hpp"
#include "tab_scanner.hpp"
#include "tab_games.hpp"
#include "tab_showcase.hpp"
#include "tab_settings.hpp"

using namespace app;

namespace {

void drawTab() {
    switch (g_tab) {
        case 0: collection::draw(); break;
        case 1: generator::draw(); break;
        case 2: scanner::draw(); break;
        default: games::draw(); break;
    }
}

void enterTab(int tab) {
    if (g_tab == 2 && tab != 2) scanner::stop();
    g_tab = tab;
    if (tab == 0) collection::rebuild();
    if (tab == 1) generator::rebuild();
    if (tab == 2) scanner::start();
    if (tab == 3) games::ensureLoaded();
}

/// Up to 0.5 pictures were kept at most 256 high: those go once, so they come again at full size
void dropSmallPictures() {
    const std::string marker = std::string(kImgDir) + "/.full";
    if (exists(marker)) return;
    for (const std::string& f : listDir(kImgDir, false)) {
        if (f.size() < 5 || f.compare(f.size() - 4, 4, ".png") != 0) continue;
        const std::string p = std::string(kImgDir) + "/" + f;
        unsigned char h[24];
        FILE* fp = fopen(p.c_str(), "rb");
        if (!fp) continue;
        const bool ok = fread(h, 1, 24, fp) == 24;
        fclose(fp);
        if (ok && ((h[20] << 24) | (h[21] << 16) | (h[22] << 8) | h[23]) == 256) remove(p.c_str());
    }
    mkdir("sdmc:/emuiibo", 0777);
    mkdir(kImgDir, 0777);
    writeText(marker, "pictures at full size\n");
}

}  // namespace

int main(int argc, char** argv) {
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&g_pad);
    initLanguage();
    settings::load();
    loadDb();   // the built-in database + the updater's file (Settings)
    ensureOwnerMii();   // Kirby Air Riders and others need a registered owner
    if (argc > 0 && argv[0] && std::strncmp(argv[0], "sdmc:/", 6) == 0) settings::g_selfPath = argv[0];
    if (!g_r.init()) return 1;
    makeBackground();
    mkdir("sdmc:/switch", 0777);
    progress("NX2 Amiibo", L("Sammlung wird gelesen ...", "Reading the collection ..."), 0, 1);
    if (settings::g_online) g_dl.start();   // nothing goes online unless allowed
    dropSmallPictures();
    scanOwned();
    enterTab(0);
    settings::firstStartQuestion([] { drawTab(); });
    settings::whatsNew([] { drawTab(); });   // once after an update
    if (settings::g_online && settings::g_autoCheck) settings::checkInBackground();

    while (appletMainLoop()) {
        padUpdate(&g_pad);
        const u64 down = padGetButtonsDown(&g_pad), held = padGetButtons(&g_pad);
        if (settings::g_open) {
            settings::input(down, repeatDirs(down, held));
            if (settings::g_quit) break;
            if (settings::g_open) settings::drawPage();
            else drawTab();
            g_r.present();
            gfx::pace();
            continue;
        }
        if ((down & HidNpadButton_Plus) && !showcase::g_open) {
            settings::open();
            continue;
        }
        if (showcase::g_open) {
            g_pics.frame();
            showcase::input(down, held);
            if (showcase::g_open) showcase::draw();
            else collection::draw();
            g_r.present();
            gfx::pace();
            continue;
        }
        if (down & (HidNpadButton_L | HidNpadButton_R)) enterTab((g_tab + ((down & HidNpadButton_R) ? 1 : 3)) % 4);
        const u64 step = repeatDirs(down, held);
        g_pics.frame();
        switch (g_tab) {
            case 0:
                collection::input(down, step);
                if (collection::g_wantShow) {
                    collection::g_wantShow = false;
                    showcase::open(collection::g_cur);
                }
                break;
            case 1: generator::input(down, step); break;
            case 2: scanner::poll(); break;
            default: games::input(down, step); break;
        }
        drawTab();
        g_r.present();
        // the start-up update check came back with a newer version: ask once
        settings::startupPrompt([] { drawTab(); });
        if (settings::g_quit) break;
        gfx::pace();
    }
    settings::stopThread();
    scanner::stop();
    games::exit();
    g_dl.stop();
    g_r.exit();
    return 0;
}
