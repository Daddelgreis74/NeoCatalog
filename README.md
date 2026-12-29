<p align="center">
  <img src="icon.jpg" alt="Switch-Game-Katalog Icon" width="140" />
</p>

# Switch-Game-Katalog

[![Language: English](https://img.shields.io/badge/Language-English-blue.svg)](README.md)
[![Language: Deutsch](https://img.shields.io/badge/Language-Deutsch-grey.svg)](README.de.md)

A modern Dark-UI Nintendo Switch Homebrew client (`SwitchGameKatalog.nro`) for your self-hosted [**switch-game-catalog**](https://github.com/Daddelgreis74/switch-game-catalog) server.

---

## Preview / Screenshots

| Catalog Grid & `INSTALLED` Badges | Direct Title Installation (`.nsp` / `.nsz` / `.xci`) |
| :---: | :---: |
| ![Catalog View](docs/preview-catalog.png) | ![Installation Progress](docs/preview-detail.png) |

| Settings & Self-Updater (`v2.1.1`) |
| :---: |
| ![Settings](docs/preview-settings.png) |

---

## Features

- **Modern Dark UI (SDL2, 1280×720):** 3D Switch app icon, 4×2 cover grid per page, local cover cache, and native Switch system font.
- **Direct Switch Installation (`.nsp`, `.nsz`, `.xci`):** Streams games, updates, and DLCs via HTTP Range requests directly into Horizon OS (`NCM` + `NS` + `ES` + `FS`) to **SD Card** or **NAND**, so they appear immediately in the **HOME Menu** — with no temporary SD card copy and no 4 GB FAT32 limit! Includes on-the-fly `.nsz` decompression (Zstd + AES-CTR), ticket import (`.tik`/`.cert`), and `.xci` `secure` partition support. Press `Y` anytime to download the raw file to your SD card instead.
- **Installation Status (`INSTALLED` / `INST`):** Shows directly in the catalog grid and game details (per Base, Update, or DLC file) which titles are already installed on your Switch.
- **Catalog Browsing, Filtering & Sorting:** Search via the native Switch on-screen keyboard (`Y`), Category & Language filters with tabs (`X`, switch tabs with `L`/`R`), Sort menu matching the web catalog (`ZR`: Release Date, Alphabetical A-Z, File Size, Rating + Ascending/Descending), and page navigation (`L` / `R`).
- **Settings & In-App Self-Update (`-`):** Server URL (automatically strips trailing `/de` or `/en`), install target (`sd` / `nand` / `download`), download folder, language (`EN` / `DE`), SSL verification, connection test, cover cache management, and **direct app updates via GitHub Releases** (`Check for App Update`).

---

## Installation on Switch

1. Download **`SwitchGameKatalog.nro`** from [GitHub Releases](../../releases) (or from the GitHub Actions workflow artifacts).
2. Copy the file to your Switch SD card at:
   ```text
   sdmc:/switch/Switch-Game-Katalog/SwitchGameKatalog.nro
   ```
3. Launch the **Homebrew Launcher** and open **Switch-Game-Katalog**.
4. Press `-` (Minus) to enter your **Server URL** (e.g. `http://192.168.178.100:30480`), test the connection, and save.

---

## Controls

| Button | Catalog | Detail View | Settings |
| :--- | :--- | :--- | :--- |
| **D-Pad / Stick** | Select game | Select file | Select option |
| **A** | Open game details | Install selected file (`.nsp`/`.nsz`/`.xci`) | Edit / Execute |
| **B** | — | Back to catalog | Cancel / Back |
| **Y** | Search (Switch keyboard) | Download raw file to SD card only | — |
| **X** | Filter menu (Categories & Languages) | — | — |
| **L / R** | Previous / Next page | — | — |
| **ZR** | Sort menu (Date / A-Z / Size / Rating + Asc/Desc) | — | — |
| **ZL** | Reset filters / Reload | — | — |
| **- (Minus)** | Open settings | — | — |
| **+ (Plus)** | Exit app | Exit app | Exit app |

---

## Configuration (`sdmc:/switch/Switch-Game-Katalog/config.json`)

A default configuration file is created automatically on first launch:

```json
{
  "serverUrl": "http://192.168.178.xxx:30480",
  "downloadDir": "sdmc:/switch/Switch-Game-Katalog/downloads",
  "language": "en",
  "installTarget": "sd",
  "verifySsl": false
}
```

> **Note on FAT32 SD Cards:** **Direct title installation (`sd` / `nand`)** automatically bypasses the 4 GB FAT32 file size limit. The 4 GB limit only applies when downloading raw files (`Y` or `installTarget: "download"`) to a FAT32 SD card.

---

## Build via GitHub Actions

The repository automatically builds `SwitchGameKatalog.nro` in the cloud via [`.github/workflows/build-nro.yml`](.github/workflows/build-nro.yml) using the official `devkitpro/devkita64:latest` container:

- **On every push/PR to `main`/`master`:** Builds `SwitchGameKatalog.nro` and uploads it as a workflow artifact (`SwitchGameKatalog`).
- **On a release tag (`v*`, e.g. `v2.4.3`):** Automatically publishes a GitHub Release with `SwitchGameKatalog.nro` attached.
