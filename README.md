# NX2 Amiibo

**Virtual amiibo for the Nintendo Switch 2**, running under
[kaiHEN](https://github.com/ouncebrew/kaihen). Works in Switch 1 and Switch 2 games.
One app to collect, create and scan amiibo and to switch the game module on per game,
plus an [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) overlay to place an
amiibo while you play.

> **Experimental.** There is no official Ultrahand release for Switch 2 yet; the overlay
> needs a Switch 2 build of Ultrahand. Without the overlay the app still works, but in
> games only real figures can be used. Use at your own risk.

Made by Pyro1992 together with Claude (Anthropic). German and English (follows the
console language, or set it in the app).

![Collection](docs/collection.jpg)

| Showcase | Games |
|---|---|
| ![Showcase: a figure on a pedestal, turned with the stick or by tilting the controller](docs/showcase.jpg) | ![Games: the module per game, with a Switch 1 / Switch 2 badge](docs/games.jpg) |

![The overlay: status and a folder of amiibo](docs/overlay.png)

## Features

**App** (L / R switch tabs, + opens the settings):

- **Collection:** every virtual amiibo on the SD card as a card with its picture, by
  series (ZL / ZR), details (series, UID, save data, owner Mii), delete. **A opens the
  showcase:** the figure big on a lit pedestal; turn it with the right stick or by tilting
  the controller, zoom (ZL / ZR), move it, flip it (X) for its details.
- **Generator:** all ~930 amiibo of the [AmiiboAPI](https://github.com/N3evin/AmiiboAPI)
  database with pictures; pick them (A, Y for a whole series) and create them (X).
  Created amiibo get a random tag UID.
- **Scan:** reads real amiibo with the controller's NFC reader and keeps them, with the
  owner's Mii and the game's save data on the figure.
- **Games:** the installed games, with a **Switch 1 / Switch 2** badge and whether they use
  amiibo; A puts the game module in (or takes it out). An existing mod module (e.g.
  SeedSwap) is never replaced without asking; its original is kept and comes back.
- **Settings:** language, update check at start, updates from this repository's releases,
  reload pictures, exit.

**Overlay:** status of the running game, place an amiibo from a folder, place the last one
again, remove it, leave it placed; save data the game writes goes back into the amiibo's
folder. R3 saves a picture of the overlay to `sdmc:/config/nx2-amiibo/shots/`.

**Game module:** goes into the game's kaiHEN mod folder
(`sdmc:/kaihen/contents/<title id>/exefs/subsdk8`). It passes everything to the real NFC
reader until the overlay places an amiibo; then the game sees that amiibo.

The amiibo are stored in the [emuiibo](https://github.com/XorTroll/emuiibo) folder format
under `sdmc:/emuiibo/amiibo/`, so existing emuiibo collections work as they are.
No Nintendo keys or data are needed or included; real amiibo `.bin` dumps are not created.

## Requirements

- Nintendo Switch 2 with kaiHEN
- For the overlay: a Switch 2 build of Ultrahand
- Internet (optional): figure pictures and updates

## Install

Copy to the SD card:

```
switch/nx2-amiibo/nx2-amiibo.nro     the app
switch/.overlays/nx2-amiibo.ovl      the overlay
```

Start the app, open **Games**, press A on a game. Start the game, open the overlay where the
game asks for an amiibo, pick a folder and a figure, A places it.

Updates: the app checks this repository's latest release at start (can be switched off in
the settings). A release needs the files `nx2-amiibo.nro` and `nx2-amiibo.ovl`.

## Deutsch (kurz)

Virtuelle amiibo für die Switch 2 (kaiHEN), für Switch-1- und Switch-2-Spiele. Die App hat
die Reiter Sammlung (mit Vitrine), Generator, Scannen und Spiele; + öffnet die
Einstellungen (Sprache, Updates, Bilder, Beenden). Das Overlay legt im Spiel ein amiibo auf.
Installation wie oben: NRO nach `switch/nx2-amiibo/`, Overlay nach `switch/.overlays/`.

## Building

devkitPro (devkitA64, libnx) with the Switch 2 toolchain additions, plus portlibs curl,
freetype, harfbuzz, libpng, lz4.

```
cd module  && make && make ATTACH=1 OUT=build-attach   # game module: normal + self-attach build
cd manager && ./gen-modules.sh && make
cd overlay && make ounce       # needs libultrahand (Switch 2 branch) in overlay/lib/libultrahand
```

## Credits and licenses

- Game module: module walking and import patching based on kaiHEN's attach module
  (ouncebrew, GPL-2.0).
- Overlay: [libultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) (ppkantorski,
  GPL-2.0).
- amiibo names, series and pictures: [AmiiboAPI](https://github.com/N3evin/AmiiboAPI)
  (N3evin, MIT); the list of games that read amiibo from amiiboapi.org.
- Folder format: [emuiibo](https://github.com/XorTroll/emuiibo) (XorTroll).
- [stb_image, stb_image_write, stb_image_resize](https://github.com/nothings/stb) (public domain).

amiibo is a trademark of Nintendo. This project is not affiliated with Nintendo.
