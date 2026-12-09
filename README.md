<div align="center">

<img src="meta/banner.png" alt="BrewShop" width="598">

# BrewShop

**A modern homebrew storefront for the Nintendo 3DS.**

Browse, search and install 3DS homebrew straight from the
[Universal-DB](https://db.universal-team.net) catalog — with a dark eShop-style
interface, threaded downloads, one-tap CIA installs and a swappable icon pack.

[![CI](https://github.com/pinkythegawd/BrewShop/actions/workflows/build.yml/badge.svg)](https://github.com/pinkythegawd/BrewShop/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/pinkythegawd/BrewShop?color=FF3E8A&label=release)](https://github.com/pinkythegawd/BrewShop/releases/latest)
[![License](https://img.shields.io/badge/license-MIT-2EE59D.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Nintendo%203DS-FFB020)

`C++17` · `libctru` · `citro2d / citro3d` · `libcurl` · `jansson`

</div>

---

## Why BrewShop

Homebrew distribution on the 3DS usually means hopping between web pages,
QR codes and file managers. BrewShop puts the whole catalog **inside the
console**, wrapped in an interface inspired by the Nintendo eShop — deep
obsidian surfaces, electric pink accents and mint highlights.

| | |
|---|---|
| **Storefront UI** | Dual-screen eShop layout — Discover / Games / Emulators / Tools / Installed tabs, 2-column card grid, swkbd search, Stars · Recent · A-Z sorting |
| **Live catalog** | Downloads [Universal-DB](https://db.universal-team.net/data/full.json) at launch; every entry is filtered, hashed and parsed into lightweight structures |
| **Install anything** | Threaded libcurl downloads with live speed, progress and B-button cancellation → **CIA** (AM service, straight to the Home Menu) or **3DSX** (Homebrew Launcher) |
| **Old-3DS friendly** | LRU icon cache (24 GPU textures, 128 px, 8×8-tiled PICA layout), free-catalog-before-render memory discipline, bounded download queue |
| **Install tracking** | `installed.json` manifest powers Installed badges and update pills across the grid |
| **Icon pack support** | Bundled 21-glyph UI sheet — or drop your own 128×128 sheet on the SD card and reskin the entire interface |

## Installation

<div align="center">

| | |
|:---:|---|
| 📦 **CIA (recommended)** | Copy `BrewShop.cia` to your SD card and install it with [FBI](https://github.com/Steveice10/FBI). It appears on your Home Menu — with banner and jingle. |
| 🚀 **3DSX** | Copy `BrewShop.3dsx` into `sdmc:/3ds/` and launch it from the [Homebrew Launcher](https://github.com/fincs/new-hbmenu). |

Grab both from the [**latest release**](https://github.com/pinkythegawd/BrewShop/releases/latest).

</div>

> Works on Old 3DS/2DS **and** New 3DS/2DS XL with Luma3DS (or CFW equivalents).
> Network features need a configured Wi-Fi connection.

## Controls

| Input | Action |
|---|---|
| **D-Pad / Circle Pad / Stylus** | Navigate & scroll (with inertia) |
| **A** | Open details / confirm install |
| **B** | Back · cancel download |
| **X** | Cycle sort mode |
| **Y** | Refresh catalog |
| **SELECT** | Search (swkbd) |
| **L / R** | Switch tabs |

## Icon pack theming

The UI chrome (tabs, search, sort, refresh, wifi, stars, pills) is drawn from a
bundled spritesheet of 21 white glyphs in
[`romfs/gfx/icons.png`](.github/gen_icons.py), tinted at draw time.

To reskin the whole app, drop your own sheet at:

```
sdmc:/3ds/BrewShop/theme/icons.png
```

Any square power-of-two PNG with **16×16 cells** in the order of the `IconId`
enum ([`include/icon_sheet.hpp`](include/icon_sheet.hpp)) works. Delete the file
(or press Y to refresh) to fall back to the bundled set.

## Building from source

Requires [devkitARM](https://devkitpro.org/wiki/Getting_Started) with the
`3ds-dev` and `3ds-portlibs` groups, plus [`makerom`](https://github.com/3DSGuy/Project_CTR/releases)
and [`bannertool`](https://github.com/Epicpkmn11/bannertool/releases) on your
`PATH` for CIA packaging:

```bash
git clone https://github.com/pinkythegawd/BrewShop.git
cd BrewShop
python3 .github/gen_icon.py     # SMDH icon
python3 .github/gen_banner.py   # Home Menu banner image (needs pillow + numpy)
python3 .github/gen_audio.py    # Home Menu banner jingle (needs numpy)
python3 .github/gen_icons.py    # UI icon spritesheet (needs pillow + numpy)
make                            # BrewShop.3dsx + BrewShop.cia
```

Every push to `main` builds both binaries automatically in CI
([`.github/workflows/build.yml`](.github/workflows/build.yml)) and attaches
them to the run — no local toolchain needed to try the latest build.

## Project structure

```
├── include/              # public headers (app, catalog, downloader, installer,
│                         # icon cache + sheet, image decode, ui, logger)
├── source/               # implementation, one translation unit per module
├── meta/                 # CIA metadata: RSF, generated icon/banner/jingle
├── romfs/gfx/            # bundled UI icon spritesheet
├── .github/
│   ├── gen_icon.py       # 48×48 SMDH icon (Pillow)
│   ├── gen_banner.py     # 256×128 Home Menu banner (Pillow, 4× supersampled)
│   ├── gen_audio.py      # banner jingle - synthesized C-major bell chime
│   ├── gen_icons.py      # 21-glyph UI spritesheet
│   └── workflows/        # devkitARM CI → 3dsx/cia artifacts
└── Makefile              # two-stage devkitARM build
```

## Credits

- [Universal-DB](https://db.universal-team.net) by the Universal-Updater team — the catalog powering BrewShop
- [devkitPro](https://devkitpro.org) — devkitARM, libctru, citro2d, citro3d
- [libcurl](https://curl.se), [jansson](https://www.digip.org/jansson/),
  [libpng](http://www.libpng.org), [libjpeg-turbo](https://libjpeg-turbo.org) — network & data plumbing
- [Inter](https://rsms.me/inter/) — typeface used in the banner artwork (SIL OFL)
- Authored by **MikePinku** ([@pinkythegawd](https://github.com/pinkythegawd))

## License

[MIT](LICENSE) — free to use, modify and redistribute. Nintendo 3DS is a
trademark of Nintendo; BrewShop is not affiliated with or endorsed by Nintendo.

---

<div align="center">

**BrewShop** · v1.0.0 · made with ⚡ for the 3DS homebrew scene

</div>
