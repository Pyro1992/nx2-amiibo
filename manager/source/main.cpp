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

}  // namespace

int main(int, char**) {
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&g_pad);
    initLanguage();
    if (!g_r.init()) return 1;
    makeBackground();
    mkdir("sdmc:/switch", 0777);
    progress("NX2 Amiibo", "Sammlung wird gelesen ...", 0, 1);
    g_dl.start();
    scanOwned();
    enterTab(0);

    while (appletMainLoop()) {
        padUpdate(&g_pad);
        const u64 down = padGetButtonsDown(&g_pad), held = padGetButtons(&g_pad);
        if (down & HidNpadButton_Plus) break;
        if (showcase::g_open) {
            g_pics.frame();
            showcase::input(down, held);
            if (showcase::g_open) showcase::draw();
            else collection::draw();
            g_r.present();
            svcSleepThread(16'000'000);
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
        svcSleepThread(16'000'000);
    }
    scanner::stop();
    games::exit();
    g_dl.stop();
    g_r.exit();
    return 0;
}
