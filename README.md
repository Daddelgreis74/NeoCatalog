<p align="center">
  <img src="icon.jpg" alt="NeoCatalog Icon" width="140" />
</p>

# NeoCatalog

[![Language: English](https://img.shields.io/badge/Language-English-blue.svg)](README.md)
[![Sprache: Deutsch](https://img.shields.io/badge/Sprache-Deutsch-red.svg)](README.de.md)
[![GitHub Release](https://img.shields.io/github/v/release/Daddelgreis74/NeoCatalog?color=8b5cf6)](https://github.com/Daddelgreis74/NeoCatalog/releases)

A modern Dark-UI Nintendo Switch Homebrew client (`NeoCatalog.nro`) for your self-hosted [**switch-game-catalog**](https://github.com/Daddelgreis74/switch-game-catalog) server.

---

## Preview / Screenshots

| Catalog Grid & `INSTALLED` Badges | Direct Title Installation (`.nsp` / `.nsz` / `.xci`) |
| :---: | :---: |
| ![Catalog View](docs/preview-catalog.png) | ![Install Progress](docs/preview-detail.png) |

| Settings & Self-Updater | 2-Tab File & Title Manager |
| :---: | :---: |
| ![Settings View](docs/preview-settings.png) | ![File & Title Manager](docs/preview-filemanager.png) |

---

## Features

- **Modern Dark UI (SDL2, 1280×720):** Seamless Switch-dark 3D app icon, 4×2 cover grid per page, local cover caching (`sdmc:/switch/NeoCatalog/cache/`), and native Switch system font rendering.
- **Direct Switch Title Installation (`.nsp`, `.nsz`, `.xci`):** Streams Base Games, Updates, and DLCs over HTTP Range requests directly into Horizon OS (`NCM` + `NS` + `ES` + `FS`) to **SD Card** or **NAND** so titles appear immediately on the **HOME Menu** — no SD staging copy required and **no 4 GB FAT32 file size limit**! Includes on-the-fly `.nsz` decompression (Zstd Solid & `NCZBLOCK` + AES-CTR re-encryption), `.tik`/`.cert` ticket import, and `.xci` `secure` partition parsing. Press `Y` in the detail view anytime to download raw files to the SD card instead.
- **Installed Title Indicators (`INSTALLED` / `INST`):** Displays green `INSTALLED` badges on already-installed games in the catalog grid and per-file `INST` badges (Base / Update / DLC) in the detail view.
- **DBI-Style Live Status Header:** Shows live **Wi-Fi % + Switch IP** (or `LAN | IP` / `Offline`) alongside **`microSD`** and **`System`** free space with usage progress bars across all screens.
- **Built-in 2-Tab File & Title Manager (`[R3]`):**
  - **Tab 1 — SD Card (`sdmc:/`):** Browse folders and files, open the `[ZL]` Actions Menu (**Copy, Cut/Move, Paste, Rename, Delete recursively, New Folder**) with clipboard status indicator.
  - **Tab 2 — Installed Titles (`[L]`/`[R]`):** Lists all installed Switch games with NACP names, Title IDs, and occupied sizes, with complete title uninstallation (`[A]`/`[X]` — removes Base, Updates & DLCs while preserving save data).
- **Catalog Browsing, Filtering & Sorting:** Search via the native Switch software keyboard (`Y`), Category & Language filter tabs (`X`, switch tabs with `L`/`R`), Sort modal (`ZR`: Release Date, Alphabetical A-Z, File Size, User Rating + Asc/Desc), and page navigation (`L` / `R`).
- **Settings & In-App Self-Updater (`-`):** Configure server URL (auto-strips trailing `/de` or `/en` SPA suffixes), install target (`sd` / `nand` / `download`), download directory, UI language (`EN` / `DE`), SSL verification, connection test, cover cache clearing, and **one-click GitHub Releases self-update** with `[A]` instant relaunch (`envSetNextLoad`).

---

## Installation on Switch

1. Download **`NeoCatalog.nro`** from [GitHub Releases](../../releases) (or from the GitHub Actions Artifacts).
2. Copy it to your Switch SD card at:
   ```text
   sdmc:/switch/NeoCatalog/NeoCatalog.nro
   ```
3. Launch the **Homebrew Launcher** and open **NeoCatalog**.
4. Press `-` (Minus) to enter your **Server URL** (e.g. `http://192.168.178.xxx:30480`), test the connection, and save.

---

## Controls

| Button | Catalog | Game Details | Settings | File & Title Manager |
| :--- | :--- | :--- | :--- | :--- |
| **D-Pad / Stick** | Select game | Select file | Select option | Select entry / title |
| **A** | Open game details | Install file (`.nsp`/`.nsz`/`.xci`) | Edit / Execute | Open folder / Uninstall title |
| **B** | — | Back to catalog | Cancel / Back | Go up / Back to catalog |
| **Y** | Search (Switch keyboard) | Download raw file to SD | — | Rename |
| **X** | Filter modal (Categories & Languages) | — | — | Delete / Uninstall title |
| **L / R** | Previous / Next page | — | — | Switch tab (`SD Card` / `Installed Titles`) |
| **ZR** | Sort modal (Date / A-Z / Size / Rating + Asc/Desc) | — | — | New folder |
| **ZL** | Reset filters / Reload | — | — | Actions menu (Copy / Cut / Paste) |
| **R3 (Right Stick)** | Open File & Title Manager | — | — | — |
| **- (Minus)** | Open Settings | — | — | — |
| **+ (Plus)** | Exit app | Exit app | Exit app | Exit app |

---

## Configuration (`sdmc:/switch/NeoCatalog/config.json`)

On first launch, a configuration file is automatically created (and legacy `sdmc:/switch/Switch-Game-Katalog/config.json` or `sdmc:/switch/Gamestore/config.json` settings are migrated automatically):

```json
{
  "serverUrl": "http://192.168.178.xxx:30480",
  "downloadDir": "sdmc:/switch/NeoCatalog/downloads",
  "language": "en",
  "installTarget": "sd",
  "verifySsl": false
}
```

> **Note on FAT32 SD Cards:** **Direct title installation (`sd` / `nand`)** automatically bypasses the 4 GB FAT32 file size limit. The 4 GB limit only applies when downloading raw files (`Y` or `installTarget: "download"`).

---

## Building via GitHub Actions

The repository automatically builds `NeoCatalog.nro` in the cloud via [`.github/workflows/build-nro.yml`](.github/workflows/build-nro.yml) inside the official `devkitpro/devkita64:latest` container:

- **On every push/PR to `main`/`master`:** Builds `NeoCatalog.nro` and uploads it as a workflow artifact (`NeoCatalog`).
- **On a release tag (`v*`, e.g. `v2.5.0`):** Automatically publishes a GitHub Release with `NeoCatalog.nro` attached.

---

## Legal & Trademark Disclaimer

> Nintendo and Nintendo Switch are registered trademarks of Nintendo Co., Ltd. NeoCatalog is an independent open-source project and is **not affiliated with, endorsed by, or associated with Nintendo Co., Ltd.** No copyrighted files, ROMs, or console keys are included.
