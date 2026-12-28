<p align="center">
  <img src="icon.jpg" alt="Switch-Game-Katalog Icon" width="140" />
</p>

# Switch-Game-Katalog

Ein moderner Dark-UI Nintendo Switch Homebrew-Client (`SwitchGameKatalog.nro`) für deinen selbstgehosteten [**switch-game-catalog**](https://github.com/Daddelgreis74/switch-game-catalog) Server.

---

## Vorschau / Screenshots

| Katalog-Grid & `INSTALLIERT`-Badges | Direkte Titel-Installation (`.nsp` / `.nsz` / `.xci`) |
| :---: | :---: |
| ![Katalog-Ansicht](docs/preview-catalog.png) | ![Installations-Fortschritt](docs/preview-detail.png) |

| Einstellungen & Self-Updater (`v2.1.1`) |
| :---: |
| ![Einstellungen](docs/preview-settings.png) |

---

## Features

- **Modernes Dark-UI (SDL2, 1280×720):** 3D-Switch-App-Icon, 4×2-Cover-Grid pro Seite, lokaler Cover-Cache und native Switch-Systemschrift.
- **Direkte Switch-Installation (`.nsp`, `.nsz`, `.xci`):** Streamt Spiele, Updates und DLCs per HTTP-Range-Requests direkt in Horizon OS (`NCM` + `NS` + `ES` + `FS`) auf **SD-Karte** oder **NAND**, sodass sie sofort im **HOME-Menü** erscheinen — ohne Zwischenkopie auf der SD-Karte und ohne 4-GB-FAT32-Limit! Inklusive on-the-fly `.nsz`-Dekomprimierung (Zstd + AES-CTR), Ticket-Import (`.tik`/`.cert`) und `.xci`-`secure`-Partition. Mit `Y` kann weiterhin jede Datei als Rohdatei auf die SD-Karte heruntergeladen werden.
- **Installations-Status (`INSTALLIERT` / `INST`):** Zeigt direkt im Katalog-Grid und in den Spieldetails (inkl. pro Base-, Update- oder DLC-Datei), welche Titel bereits auf der Switch installiert sind.
- **Katalog-Browsing, Filter & Sortierung:** Suche über die native Switch-Bildschirmtastatur (`Y`), Kategorie- & Sprachfilter mit Tabs (`X`, Tab-Wechsel mit `L`/`R`), Sortier-Menü wie im Web-Katalog (`ZR`: Veröffentlichungsdatum, Alphabetisch A-Z, Dateigröße, Bewertung + Aufsteigend/Absteigend) und Seitenwechsel (`L` / `R`).
- **Einstellungen & In-App Self-Update (`-`):** Server-URL (bereinigt automatisch `/de` oder `/en` am Ende), Installationsziel (`sd` / `nand` / `download`), Download-Ordner, Sprache (`DE` / `EN`), SSL-Prüfung, Verbindungstest, Cover-Cache-Verwaltung sowie **direktes App-Update über GitHub Releases** (`Nach App-Update suchen`).

---

## Installation auf der Switch

1. Lade **`SwitchGameKatalog.nro`** aus den [GitHub Releases](../../releases) (oder aus den GitHub Actions Artifacts) herunter.
2. Kopiere die Datei auf deine Switch-SD-Karte nach:
   ```text
   sdmc:/switch/SwitchGameKatalog/SwitchGameKatalog.nro
   ```
3. Starte den **Homebrew Launcher** und öffne **Switch-Game-Katalog**.
4. Drücke `-` (Minus), um deine **Server-URL** einzutragen (z. B. `http://192.168.178.100:30480`), teste die Verbindung und speichere.

---

## Steuerung

| Taste | Katalog | Detailansicht | Einstellungen |
| :--- | :--- | :--- | :--- |
| **Steuerkreuz / Stick** | Spiel auswählen | Datei auswählen | Option auswählen |
| **A** | Spieldetails öffnen | Ausgewählte Datei installieren (`.nsp`/`.nsz`/`.xci`) | Bearbeiten / Ausführen |
| **B** | — | Zurück zum Katalog | Abbrechen / Zurück |
| **Y** | Suche (Switch-Tastatur) | Datei nur auf SD-Karte herunterladen | — |
| **X** | Filter-Menü (Kategorien & Sprachen) | — | — |
| **L / R** | Vorherige / Nächste Seite | — | — |
| **ZR** | Sortier-Menü (Datum / A-Z / Größe / Bewertung + Asc/Desc) | — | — |
| **ZL** | Filter zurücksetzen / Neu laden | — | — |
| **- (Minus)** | Einstellungen öffnen | — | — |
| **+ (Plus)** | App beenden | App beenden | App beenden |

---

## Konfiguration (`sdmc:/switch/Switch-Game-Katalog
/config.json`)

Beim ersten Start wird automatisch eine Konfigurationsdatei angelegt:

```json
{
  "serverUrl": "http://192.168.178.xxx:30480",
  "downloadDir": "sdmc:/switch/Switch-Game-Katalog
/downloads",
  "language": "de",
  "installTarget": "sd",
  "verifySsl": false
}
```

> **Hinweis zu FAT32-SD-Karten:** Die **direkte Titel-Installation (`sd` / `nand`)** umgeht das 4-GB-FAT32-Limit automatisch. Nur beim reinen Rohdatei-Download (`Y` oder `installTarget: "download"`) gilt bei FAT32 weiterhin das 4-GB-Dateilimit.

---

## Build via GitHub Actions

Das Repository baut `SwitchGameKatalog.nro` automatisch in der Cloud über [`.github/workflows/build-nro.yml`](.github/workflows/build-nro.yml) im offiziellen `devkitpro/devkita64:latest`-Container:

- **Bei jedem Push/PR auf `main`/`master`:** Baut `SwitchGameKatalog.nro` und lädt es als Workflow-Artifact (`SwitchGameKatalog`) hoch.
- **Bei einem Release-Tag (`v*`, z. B. `v2.1.1`):** Veröffentlicht automatisch ein GitHub Release mit `SwitchGameKatalog.nro` als Download.

---

## English Overview

**Switch-Game-Katalog** (`SwitchGameKatalog.nro`) is a native Nintendo Switch Homebrew client for **[switch-game-catalog](https://github.com/Daddelgreis74/switch-game-catalog)**:
- **Direct HTTP Title Installation (`.nsp`, `.nsz`, `.xci`)** to SD Card or NAND via Horizon OS (`NCM`/`NS`/`ES`/`FS`), with on-the-fly Zstd + AES-CTR `.nsz` decompression and no 4 GB FAT32 limit.
- **Installed Badges:** Shows `INSTALLED` in the catalog grid and per-file `INST` badges in the detail view.
- **Catalog Filtering & Sorting:** Software keyboard search (`Y`), Categories/Languages tabs (`X`), Sort modal (`ZR`), and in-app GitHub Releases self-updater (`-`).
