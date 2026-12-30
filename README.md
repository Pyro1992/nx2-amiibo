<p align="center">
  <img src="docs/logo.png" width="150" alt="NX2 Amiibo logo">
</p>

<h1 align="center">NX2 Amiibo</h1>

> [!CAUTION]
> **Experimental:** Use at your own risk. Back up your SD card before you install it.
> This app was created and tested for my own personal use.

**Virtual amiibo for the Nintendo Switch 2**, running under
[kaiHEN](https://github.com/ouncebrew/kaihen) (I use the fork by
[ppkantorski](https://github.com/ppkantorski/kaihen)). Works in Switch 1 and Switch 2
games; tested on my own console with my own Switch 1 and Switch 2 titles.

> [!NOTE]
> It only works with games that are installed and started from the HOME menu: real games
> and SeedSwap installs. It does **not** work with NX2-Flow or other loaders that start a
> game through the homebrew menu (title override).

NX2 Amiibo has three parts:

- **the app** (`nx2-amiibo.nro`): collect, create and scan amiibo, and switch the game module on per game
- **the overlay** (`nx2-amiibo.ovl`, for [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay), **optional**): place an amiibo while you play
- **the game module** (a `subsdk` the app puts into a game's kaiHEN mod folder): makes the game see the amiibo you placed

> **Note:** There is no official Ultrahand release for Switch 2 yet. The overlay needs a
> Switch 2 build of Ultrahand. Without the overlay the app still works, but in games only
> real figures can be used.

### New in 1.2.0: the overlay shows the amiibo your game supports

Start a game, open the overlay, and **Supported amiibo** at the top lists every figure on
your SD card that this game reads, from all folders. No more searching through 40 Zelda
figures for the one that Skyward Sword HD knows. Below it are the ones you do not have yet.
It covers the 71 games in the amiiboapi.org database. New games come with **Settings → Update
the amiibo database** in the app.

<p align="center"><img src="docs/supported-amiibo.png" width="380" alt="The overlay in a running game: Supported amiibo, 33"></p>

Made by Pyro1992 together with Claude (Anthropic). German and English (follows the
console language, or set it in the app).

![Collection](docs/collection.jpg)

| Showcase | Games |
|---|---|
| ![Showcase: a figure on a pedestal, turned with the stick or by tilting the controller](docs/showcase.jpg) | ![Games: the module per game, with a Switch 1 / Switch 2 badge](docs/games.jpg) |

![The overlay: status and a folder of amiibo](docs/overlay.png)

## Requirements

- Nintendo Switch 2 with kaiHEN (1.0.0 or newer for the global module)
- For the overlay: a Switch 2 build of Ultrahand
- Internet (optional): pictures and updates. It stays off until you allow it in the app.

> **⚠️ WARNING:** Never connect via Wi-Fi or LAN without **90DNS** enabled and **IPv6**
> disabled! *Keep in mind that 90DNS may not be 100% safe. Use at your own risk.*

### Note

The amiibo database (names and series of ~950 amiibo, from
[amiiboapi.org](https://www.amiiboapi.org)) is built into the app, so creating
amiibo works **without internet**. Internet is only used for the pictures (downloaded
from the AmiiboAPI repository into `sdmc:/emuiibo/.images/`), for updating the database
(Settings) and for app updates.

The app does **not** create amiibo `.bin` dumps and contains nothing from Nintendo: no
keys, no data. It only writes the `amiibo.json` files (plus Mii and save data for scanned
figures) in the [emuiibo](https://github.com/XorTroll/emuiibo) folder format.

Loading the pictures for many amiibo takes a while. The app scales them down for space
and speed.

## Install

Copy the `switch` folder to the root of the SD card:

```
switch/nx2-amiibo/nx2-amiibo.nro     the app
```

**Optional: the overlay.** It is in its own folder because there is **no official
Ultrahand for Switch 2 yet**. Install it only if you already run a Switch 2 build of
Ultrahand. Without it the app works fully, but in games only real figures can be used.
If you have one, copy the `switch` folder from `Optional (Overlay, braucht Ultrahand)` to
the root of the SD card as well:

```
switch/.overlays/nx2-amiibo.ovl      the overlay
```

## Quick start

1. Start the **app**.
2. Get some amiibo: create them in **Generator**, or read your real figures in **Scan**.
3. Open **Games** and press **A** on the game you want to play. The app puts the game module
   into the game's mod folder.
4. Start the game. When it asks for an amiibo, open the **overlay**, pick a folder and a
   figure, and press **A**. The game "reads" it as if you held it on the NFC reader.

Tested with my own amiibo figures, the Ultrahand overlay and the Allmiibo NFC emulator.

## The app

L / R switch tabs, **+** opens the settings.

- **Collection:** every virtual amiibo on the SD card as a card with its picture, by
  series (ZL / ZR), with details (series, UID, save data, owner Mii) and delete.
  **A opens the showcase:** the figure big on a lit pedestal. Turn it with the right stick
  or by tilting the controller, zoom (ZL / ZR), move it, or flip it (X) to see its details.
- **Generator:** all ~950 amiibo of the [amiiboapi.org](https://www.amiiboapi.org)
  database with pictures, including the Kirby Air Riders figures (the newer, larger format
  with the extended save area). Pick them (A, or Y for a whole series) and create them (X).
  Created amiibo get a random tag UID.
- **Scan:** reads real amiibo with the controller's NFC reader and keeps them, with the
  owner's Mii and the game's save data on the figure.
- **Games:** the installed games, with a **Switch 1 / Switch 2** badge and whether they use
  amiibo. A puts the game module in or takes it out, and Y updates all modules after an
  app update. **Minus** sets all games at once: the global module (experimental, see below),
  a module per game, or none. If a game already has another mod module (e.g. SeedSwap), the app asks first:
  install beside it, or replace it. The original is kept as `subsdkN.bak` and comes back
  when you take the module out.
- **Settings:** language, internet (pictures + updates), update check at start, updates
  from this repository's releases, reload pictures, **expert: FPS counter in the module**,
  the **owner Mii** of virtual amiibo (one of the console's Miis; games like Kirby Air
  Riders need a registered owner, and the app takes the console's first Mii by itself),
  an FPS display, **update the amiibo database** from amiiboapi.org (newer figures, and
  which games read which amiibo, without a new app version), exit.

## The overlay

- **Supported amiibo:** the figures on your SD card that the running game reads, and the
  names of those you lack. The row is there when the game is in the built-in list (71 games
  from amiiboapi.org). The overlay does not go online: to get newer games, use **Settings →
  Update the amiibo database** in the app.
- **Top right:** which module runs in the game (global, per game, or none).
- **Game:** the status of the running game: whether the module is in it, and what the game
  read last.
- **Place again:** places the last amiibo again (handy for games that read the same figure
  every day).
- **Remove amiibo:** takes the amiibo off the reader.
- **Folders:** pick a series folder, then a figure. **A** places it.
- Save data the game writes to the amiibo goes back into the amiibo's folder, as on a real figure.
- **R3** saves a picture of the overlay to `sdmc:/config/nx2-amiibo/shots/`.

## How it works

There is no way to replace the system's NFC service under kaiHEN the way emuiibo does
under Atmosphere. So NX2 Amiibo works **inside the game** instead:

1. **The module goes into the game.** The app writes the game module to
   `sdmc:/kaihen/contents/<title id>/exefs/subsdk8`. kaiHEN's LayeredFS loads it as one more
   code module (`subsdk`) of the game. kaiHEN gives every mod module a free `subsdk`
   slot, so it does not clash with the game's own modules.
2. **It hooks in before the game starts.** The game's loader (rtld) runs the module's
   initializer after it linked all the game's modules, before the game's `main`. The
   module then points the game's links to the SDK's `nn::nfp` functions (initialize,
   list devices, start detection, mount, get model info, read and write save data, ...)
   at its own functions.
3. **Real figures keep working.** As long as no amiibo is placed, every call goes straight
   on to the real NFC reader. The game cannot tell any difference.
4. **The overlay places an amiibo.** The module keeps a small data block in its memory.
   The overlay finds the game's process through kaiHEN, writes the chosen amiibo (its
   `amiibo.json`, Mii and save data) into that block, and tells the module. The module
   then fires the game's "amiibo detected" event and answers the game's `nn::nfp` calls
   with that amiibo, like a real figure on the reader. After the game has read it, the
   amiibo is "taken off" again, unless you choose to leave it placed.

**How the overlay reaches the game:** the overlay needs the game's process handle, which
kaiHEN hands out only for processes that "attached" themselves.

- **Switch 2 games** (title ID `04...`) with `[modules] attach = 1` in
  `sdmc:/kaihen/config/kaihen.ini`: kaiHEN adds its own attach module, so the app installs
  the normal build of the game module.
- **Switch 1 games** (title ID `01...`), and Switch 2 games with `attach = 0`: kaiHEN does
  not attach these. The app installs the **self-attaching build**, which attaches the game
  itself. The app picks the right build on its own (see "Variant" in the game's details).

### Experimental: one module for all games

Instead of a module in every game's folder, one file works for all games, Switch 1 and Switch 2.
It needs **kaiHEN 1.0.0 or newer**, the regular release: since then a kaiHEN plugin can add modules
to games. Before 1.3.0 this needed a kaiHEN you had to build yourself.

**Switch it on:** in the app, **Games** tab, **Minus**, **All to global**. The app writes three things
and starts the plugin:

- `sdmc:/kaihen/plugins/nx2-amiibo/nx2-amiibo.nso`: the plugin. It only asks kaiHEN to add the module
  and waits. It has to run when a game starts.
- `sdmc:/config/nx2-amiibo/module/core.nso`: the module.
- `sdmc:/config/nx2-amiibo/module/exceptions.txt`: only if you leave games out.

**If a game does not like it:** select the game, press **Minus** and choose **Remove global for this
game**. That takes effect the next time the game starts. The file has one line per game,
`X<title id>` and a note.

`[modules] attach = 0` in `kaihen.ini` also keeps the module out, for every game or for one.
A game that still has its own module keeps using that one.

In most games the global module works as described above. Some games (Mario Tennis Fever) do not
list their amiibo calls in their import tables; there it redirects the `nn::nfp` functions of the
SDK in the game's memory. The game's own code and files are not changed.

### Expert: FPS counter in the module

Before 1.0.0, kaiHEN's FPS counter (`subsdk_fps`, used by FPS overlays such as my NX2 Monitor, or
Sky-OC) came with kaiHEN's attach module and only ran in Switch 2 games.

If you switch on **Settings → Expert: FPS counter in the module**, games that get the
self-attaching build get a build with kaiHEN's frame counter and CPU load sampler built
in. FPS overlays then show FPS and CPU load in Switch 1 games too, and amiibo keep working
as before. The app offers to switch the modules that are already installed. You can also
do it later with **Y** in Games.

**Not together with [Lite Salt](https://github.com/ppkantorski/Lite-Salt):** kaiHEN 1.0.0 has no FPS
counter of its own any more, Lite Salt counts the frames of Switch 1 and Switch 2 games instead. When it
is installed, the app leaves its own counter out. Press **Y** in Games to update games that still have it.

It is off by default. It hooks the game's graphics, so if a game crashes with it, switch
it off again.

## Files

| Path | What |
|---|---|
| `sdmc:/emuiibo/amiibo/<series>/<figure>/` | your amiibo, in the [emuiibo](https://github.com/XorTroll/emuiibo) folder format, so existing emuiibo collections work as they are |
| `sdmc:/emuiibo/.images/` | the pictures |
| `sdmc:/kaihen/contents/<title id>/exefs/subsdk8` | the game module of a game |
| `sdmc:/kaihen/contents/<title id>/nx2amiibo.txt` | which slot the module uses and which original it replaced |
| `sdmc:/kaihen/plugins/nx2-amiibo/` | the plugin for the global module (experimental) |
| `sdmc:/config/nx2-amiibo/module/` | the global module and the games left out of it |
| `sdmc:/config/nx2-amiibo/settings.ini` | the settings |
| `sdmc:/config/nx2-amiibo/owner-mii.bin` | the owner Mii of virtual amiibo without a Mii of their own |
| `sdmc:/config/nx2-amiibo/amiibo_db.tsv` | the updated amiibo database (Settings), merged over the built-in one |
| `sdmc:/config/nx2-amiibo/amiibo_games.tsv` | which amiibo each game reads, saved by the same update |

## Updates

The app can check this repository's latest release (only with internet allowed; the check
at start can be switched off). A release needs the files `nx2-amiibo.nro` and
`nx2-amiibo.ovl`. After an app update, open **Games** and press **Y** so the installed
games get the new module.

## Uninstall

In **Games**, press **Minus** and choose **Remove all** (originals come back).
Then delete `switch/nx2-amiibo/`, `switch/.overlays/nx2-amiibo.ovl` and
`config/nx2-amiibo/`. Keep `emuiibo/` if you want to keep your amiibo.

## Building

You need devkitPro with the Switch 2 devkit from
[ouncebrew/ounce-devkit](https://github.com/ouncebrew/ounce-devkit) (libounce, libkaihen;
its Docker image works too), and the Switch portlibs curl, freetype, harfbuzz, libpng and lz4.

The app, the plugin and the overlay need the **libkaihen of kaiHEN 1.0.0** or newer. If your devkit has
an older one (20261201.1), build it from kaiHEN's source first:

```
git clone https://github.com/ouncebrew/kaihen.git
cd kaihen/libkaihen && make install
```

Then:

```
git clone --recurse-submodules https://github.com/Pyro1992/nx2-amiibo.git
cd nx2-amiibo
cd module  && make && make ATTACH=1 OUT=build-attach && make ATTACH=1 FPS=1 OUT=build-fps && make GLOBAL=1 OUT=build-global && cd ..
cd plugin  && make && cd ..                         # nx2-amiibo.nso, embedded in the app
cd manager && ./gen-modules.sh && make && cd ..    # nx2-amiibo.nro
cd overlay && make ounce                            # nx2-amiibo.ovl
```

`overlay/lib/libultrahand` is a submodule (ppkantorski/libultrahand, branch `nx2-develop`).
If you cloned without `--recurse-submodules`: `git submodule update --init`.

## Credits and licenses

- Game module: module walking and import patching based on kaiHEN's attach module; the FPS
  build contains kaiHEN's frame counter and core sampler (ouncebrew, ppkantorski, GPL-2.0).
- Overlay: [libultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) (ppkantorski,
  GPL-2.0).
- amiibo names, series and pictures: [AmiiboAPI](https://github.com/N3evin/AmiiboAPI)
  (N3evin, MIT) and its continuation at [amiiboapi.org](https://www.amiiboapi.org)
  (8bitDream); the list of games and the amiibo they read from amiiboapi.org.
- Kirby Air Riders (format 3) figures: [kaiibo](https://github.com/WolfThatMoos/kaiibo)
  (WolfThatMoos, GPL-2.0) found that these figures report their model variant + 0x20 and use a
  0x60-byte extended application area; NX2 Amiibo's implementation is its own code.
- Folder format: [emuiibo](https://github.com/XorTroll/emuiibo) (XorTroll).
- [stb_image, stb_image_write, stb_image_resize](https://github.com/nothings/stb) (public domain).

amiibo is a trademark of Nintendo. This project is not affiliated with Nintendo.
