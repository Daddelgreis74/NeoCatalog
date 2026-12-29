<p align="center">
  <img src="icon.jpg" alt="NeoCatalog Icon" width="140" />
</p>

# NeoCatalog

[![Language: English](https://img.shields.io/badge/Language-English-blue.svg)](README.md)
[![Sprache: Deutsch](https://img.shields.io/badge/Sprache-Deutsch-red.svg)](README.de.md)
[![GitHub Release](https://img.shields.io/github/v/release/Daddelgreis74/NeoCatalog?color=8b5cf6)](https://github.com/Daddelgreis74/NeoCatalog/releases)

Ein moderner Dark-UI Nintendo Switch Homebrew-Client (`NeoCatalog.nro`) für deinen selbstgehosteten [**switch-game-catalog**](https://github.com/Daddelgreis74/switch-game-catalog) Server.

---

## Vorschau / Screenshots

| Katalog-Grid & `INSTALLIERT`-Badges | Direkte Titel-Installation (`.nsp` / `.nsz` / `.xci`) |
| :---: | :---: |
| ![Katalog-Ansicht](docs/preview-catalog.png) | ![Installations-Fortschritt](docs/preview-detail.png) |

| Einstellungen & Self-Updater | 2-Tab Datei- & Titel-Manager |
| :---: | :---: |
| ![Einstellungen](docs/preview-settings.png) | ![Datei- und Titel-Manager](docs/preview-filemanager.png) |

---

## Features

- **Modernes Dark-UI (SDL2, 1280×720):** Nahtlos eingepasstes 3D-Switch-App-Icon, 4×2-Cover-Grid pro Seite, lokaler Cover-Cache (`sdmc:/switch/NeoCatalog/cache/`) und native Switch-Systemschrift.
- **Direkte Switch-Installation (`.nsp`, `.nsz`, `.xci`):** Streamt Spiele, Updates und DLCs per HTTP-Range-Requests direkt in Horizon OS (`NCM` + `NS` + `ES` + `FS`) auf **SD-Karte** oder **NAND**, sodass sie sofort im **HOME-Menü** erscheinen — ohne Zwischenkopie auf der SD-Karte und **ohne 4-GB-FAT32-Limit**! Inklusive on-the-fly `.nsz`-Dekomprimierung (Zstd Solid & `NCZBLOCK` + AES-CTR-Verschlüsselung), Ticket-Import (`.tik`/`.cert`) und `.xci`-`secure`-Partition. Mit `Y` kann weiterhin jede Datei als Rohdatei auf die SD-Karte heruntergeladen werden.
- **Installations-Status (`INSTALLIERT` / `INST`):** Zeigt direkt im Katalog-Grid und in den Spieldetails (inkl. pro Base-, Update- oder DLC-Datei), welche Titel bereits auf der Switch installiert sind.
- **Live-Status-Kopfzeile (DBI-Stil):** Zeigt auf allen Seiten live **Wi-Fi % + Switch-IP** (bzw. `LAN | IP` / `Offline`) sowie **`microSD`** und **`System`** freien Speicher inkl. Belegungs-Fortschrittsbalken.
- **Integrierter 2-Tab Datei- & Titel-Manager (`[R3]`):**
  - **Tab 1 — SD-Karte (`sdmc:/`):** Ordner & Dateien durchsuchen, `[ZL]` Aktions-Menü (**Kopieren, Ausschneiden/Verschieben, Einfügen, Umbenennen, rekursiv Löschen, Neuer Ordner**) mit Zwischenablage-Anzeige.
  - **Tab 2 — Installierte Titel (`[L]`/`[R]`):** Listet alle installierten Spiele mit Namen, Title ID und belegtem Speicherplatz auf und ermöglicht die komplette Deinstallation (`[A]`/`[X]` — entfernt Base, Updates & DLCs, Spielstände bleiben erhalten).
- **Katalog-Browsing, Filter & Sortierung:** Suche über die native Switch-Bildschirmtastatur (`Y`), Kategorie- & Sprachfilter mit Tabs (`X`, Tab-Wechsel mit `L`/`R`), Sortier-Menü wie im Web-Katalog (`ZR`: Veröffentlichungsdatum, Alphabetisch A-Z, Dateigröße, Bewertung + Aufsteigend/Absteigend) und Seitenwechsel (`L` / `R`).
- **Einstellungen & In-App Self-Update (`-`):** Server-URL (bereinigt automatisch `/de` oder `/en` am Ende), Installationsziel (`sd` / `nand` / `download`), Download-Ordner, Sprache (`DE` / `EN`), SSL-Prüfung, Verbindungstest, Cover-Cache-Verwaltung sowie **direktes App-Update über GitHub Releases** mit Neustart per `[A]` (`envSetNextLoad`).

---

## Installation auf der Switch

1. Lade **`NeoCatalog.nro`** aus den [GitHub Releases](../../releases) (oder aus den GitHub Actions Artifacts) herunter.
2. Kopiere die Datei auf deine Switch-SD-Karte nach:
   ```text
   sdmc:/switch/NeoCatalog/NeoCatalog.nro
   ```
3. Starte den **Homebrew Launcher** und öffne **NeoCatalog**.
4. Drücke `-` (Minus), um deine **Server-URL** einzutragen (z. B. `http://192.168.178.xxx:30480`), teste die Verbindung und speichere.

---

## Steuerung

| Taste | Katalog | Detailansicht | Einstellungen | Datei- & Titel-Manager |
| :--- | :--- | :--- | :--- | :--- |
| **Steuerkreuz / Stick** | Spiel auswählen | Datei auswählen | Option auswählen | Eintrag / Titel auswählen |
| **A** | Spieldetails öffnen | Datei installieren (`.nsp`/`.nsz`/`.xci`) | Bearbeiten / Ausführen | Ordner öffnen / Titel deinstallieren |
| **B** | — | Zurück zum Katalog | Abbrechen / Zurück | Ebene hoch / Zurück zum Katalog |
| **Y** | Suche (Switch-Tastatur) | Datei nur auf SD-Karte herunterladen | — | Umbenennen |
| **X** | Filter-Menü (Kategorien & Sprachen) | — | — | Löschen / Titel deinstallieren |
| **L / R** | Vorherige / Nächste Seite | — | — | Tab wechseln (`SD-Karte` / `Installierte Titel`) |
| **ZR** | Sortier-Menü (Datum / A-Z / Größe / Bewertung + Asc/Desc) | — | — | Neuer Ordner |
| **ZL** | Filter zurücksetzen / Neu laden | — | — | Aktions-Menü (Kopieren / Verschieben / Einfügen) |
| **R3 (Rechter Stick)** | Datei- & Titel-Manager öffnen | — | — | — |
| **- (Minus)** | Einstellungen öffnen | — | — | — |
| **+ (Plus)** | App beenden | App beenden | App beenden | App beenden |

---

## Konfiguration (`sdmc:/switch/NeoCatalog/config.json`)

Beim ersten Start wird automatisch eine Konfigurationsdatei angelegt (vorhandene Konfigurationen aus `sdmc:/switch/Switch-Game-Katalog/config.json` oder `sdmc:/switch/Gamestore/config.json` werden automatisch übernommen):

```json
{
  "serverUrl": "http://192.168.178.xxx:30480",
  "downloadDir": "sdmc:/switch/NeoCatalog/downloads",
  "language": "de",
  "installTarget": "sd",
  "verifySsl": false
}
```

> **Hinweis zu FAT32-SD-Karten:** Die **direkte Titel-Installation (`sd` / `nand`)** umgeht das 4-GB-FAT32-Limit automatisch. Nur beim reinen Rohdatei-Download (`Y` oder `installTarget: "download"`) gilt bei FAT32 weiterhin das 4-GB-Dateilimit.

---

## Build via GitHub Actions

Das Repository baut `NeoCatalog.nro` automatisch in der Cloud über [`.github/workflows/build-nro.yml`](.github/workflows/build-nro.yml) im offiziellen `devkitpro/devkita64:latest`-Container:

- **Bei jedem Push/PR auf `main`/`master`:** Baut `NeoCatalog.nro` und lädt es als Workflow-Artifact (`NeoCatalog`) hoch.
- **Bei einem Release-Tag (`v*`, z. B. `v2.5.0`):** Veröffentlicht automatisch ein GitHub Release mit `NeoCatalog.nro` als Download.

---

## Rechtlicher Hinweis

> Nintendo und Nintendo Switch sind eingetragene Marken der Nintendo Co., Ltd. NeoCatalog ist ein unabhängiges Open-Source-Projekt und steht **in keiner Verbindung zu Nintendo Co., Ltd.** Es werden keine urheberrechtlich geschützten Dateien, ROMs oder Konsolen-Keys mitgeliefert.
