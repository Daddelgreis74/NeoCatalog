# Switch-Game-Katalog
Ein moderner Dark-UI Nintendo Switch Homebrew-Client (`Switch-Game-Katalog`) für deinen selbstgehosteten [**switch-game-catalog**](https://github.com/Daddelgreis74/switch-game-catalog) Server.

---

## Features

- **Modernes Dark-UI (SDL2, 1280×720):** Cover-Grid (4×2 pro Seite) mit lila Akzenten, flüssiger Navigation und Switch-Systemschrift.
- **Katalog-Browsing, Filter & Sortierung:** Suche über die native Switch-Bildschirmtastatur (`Y`), Kategorie- & Sprachfilter mit Tabs (`X`, Tab-Wechsel mit `L`/`R`), Sortier-Menü wie im Web-Katalog (`ZR`: Veröffentlichungsdatum, Alphabetisch A-Z, Dateigröße, Bewertung + Aufsteigend/Absteigend) und Seitenwechsel (`L` / `R`).
- **Direkte Switch-Installation (`.nsp`, `.nsz`, `.xci`) & SD-Downloads:** Installiert Spiele, Updates und DLCs per HTTP-Range-Streaming direkt in Horizon OS (`NCM`/`NS`/`ES`, inkl. Zstd-Entpackung für `.nsz`) auf **SD-Karte** oder **NAND**, sodass sie sofort im **HOME-Menü** erscheinen (umgeht auch das FAT32-4-GB-Limit!). Mit `Y` kann weiterhin jede Datei als Rohdatei auf die SD-Karte heruntergeladen werden.
- **Einstellungen & In-App Self-Update (`-`):** Server-URL, Download-Ordner, Sprache (`DE` / `EN`), SSL-Prüfung, Verbindungstest, Cover-Cache-Verwaltung sowie **direktes App-Update über GitHub Releases** (`Nach App-Update suchen`).

---

## Installation auf der Switch

1. Lade `Switch-Game-Katalog` aus den [GitHub Releases](../../releases) (oder aus den GitHub Actions Artifacts) herunter.
2. Kopiere die Datei auf deine Switch-SD-Karte nach:
   ```text
   sdmc:/switch/Gamestore/Gamestore.nro
   ```
3. Starte den **Homebrew Launcher** und öffne **Gamestore**.
4. Drücke `-` (Minus), um deine **Server-URL** einzutragen (z. B. `http://192.168.178.100:3000`), teste die Verbindung und speichere.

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

## Konfiguration (`sdmc:/switch/Gamestore/config.json`)

Beim ersten Start wird automatisch eine Konfigurationsdatei angelegt:

```json
{
  "serverUrl": "http://192.168.178.100:3000",
  "downloadDir": "sdmc:/switch/Gamestore/downloads",
  "language": "de",
  "verifySsl": false
}
```

> **Hinweis zu FAT32-SD-Karten:** Auf FAT32-formatierten SD-Karten gilt ein 4-GB-Dateilimit. Größere Dateien (> 4 GB) erfordern eine exFAT-SD-Karte oder gesplittete Dateien auf dem Server.

---

## Build via GitHub Actions

Das Repository baut `Gamestore.nro` automatisch in der Cloud über [`.github/workflows/build-nro.yml`](.github/workflows/build-nro.yml) im offiziellen `devkitpro/devkita64:latest`-Container:

- **Bei jedem Push/PR auf `main`/`master`:** Baut `Gamestore.nro` und lädt es als Workflow-Artifact hoch.
- **Bei einem Release-Tag (`v*`, z. B. `v1.0.0`):** Veröffentlicht automatisch ein GitHub Release mit `Gamestore.nro` als Download.
