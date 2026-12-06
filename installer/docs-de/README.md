# NordLabAI

KI-Assistent in Archicad 27–30: Projekt-Chat, Befehlskatalog für Archicad, Szenario-Paletten,
Dokumente und Aktionsjournal.

![NordLabAI-Palette](docs/app-preview.png)

> Projektstatus — [`PROJECT_STATE.md`](PROJECT_STATE.md) ·
> Status der Katalog-Website — [`docs/site-state.md`](docs/site-state.md) ·
> Versionshinweise — [`docs/release-notes-1.2.0.md`](docs/release-notes-1.2.0.md)

## Funktionen

- **Projekt-Chat** in vier Modi: Fragen (nur Lesen), Plan (Schrittplan), Erstellen
  (Szenario-Entwicklung), Agent (Ausführung von Befehlen). Bis zu 50 Schritte pro Zug.
- **Katalog mit 832 Archicad-Befehlen** mit Ein- und Ausgabeschemata, Beispielen und Bezeichnungen
  in RU/EN/ES/DE.
- **Szenarien** — wiederholbare Operationen mit Parametern und eigener Palette; Probelauf, Tabelle,
  Auswahl, Austausch von `.nlscenario`-Paketen.
- **Dokumente** — PDF, Excel, Word, PowerPoint, Bilder; Tabellen als CSV.
- **Journal und Rezepte** — was bereits ausgeführt wurde, mit welchen Parametern und mit welchem
  Ergebnis.
- **Hilfe direkt in Archicad** — das Menü „Hilfe“ mit dem vollständigen Handbuch und einer Suche
  über die Abschnitte.
- **Links und Pfade im Chat sind anklickbar**: eine URL öffnet im Browser, ein Pfad im Explorer.

## Anforderungen

| Was | Wozu |
|---|---|
| Windows 10/11 x64 | das Add-in ist für Windows gebaut |
| Archicad 27, 28, 29 oder 30 | ein eigener `.apx`-Build für jede Version |
| Modellschlüssel | DeepSeek oder ein anderer OpenAI-kompatibler Anbieter |

## Installation

Fertiges Installationsprogramm: `installer\out\NordLabAI-Setup-<Version>.exe` (wird von
`tools\build-installer.ps1` gebaut). Es ermittelt, welche Archicad-Versionen installiert sind und in
welcher Sprache sie laufen, und startet das passende Paket; ist keine passende Sprache vorhanden,
wird das englische Paket verwendet. Unbeaufsichtigte Installation:
`NordLabAI-Setup-<Version>.exe /quiet`.

Sie können auch direkt installieren: `NordLabAI-<Version>-ru.msi`, `NordLabAI-<Version>-en.msi`,
`NordLabAI-<Version>-de.msi` oder `NordLabAI-<Version>-es.msi` — etwa für die Bereitstellung über
Gruppenrichtlinien. Der Assistent legt die Dateien in `C:\Program Files\NordLabAI\` ab und
registriert das Add-in in jeder gefundenen Archicad-Version; Administratorrechte sind erforderlich.
Nach der Installation: Archicad → Menü **NordLab AI** → „Einstellungen“ → Anbieter, Schlüssel,
„Prüfen“.

Das Installationsprogramm lässt Benutzerdaten (`%APPDATA%\NordLabAI`, `Dokumente\NordLabAI`)
unverändert.

## Wo die KI arbeitet

NordLab → Settings → **Wo die KI arbeitet** bietet vier Varianten: **Claude-Abo** (die
Schaltfläche „Mit Claude verbinden“ öffnet die Erweiterung NordLab in Claude Desktop; dort
„Installieren“ und in einem **neuen** Chat schreiben), **eigener API-Schlüssel** (Chat in der
Palette), **anderes KI-Programm** (fertige MCP-Einstellungen für Claude Code, Cursor, VS Code,
Windsurf, LM Studio) und **noch unklar**.

Am einfachsten für jedes KI-Programm, das Befehle auf dem Rechner ausführen kann: „Lies
`C:\Program Files\NordLabAI\docs\ai-setup.md` und verbinde NordLab“ — eine Schritt-für-Schritt-
Anleitung für die KI. Programme außer Claude Desktop brauchen Node.js 22+ LTS. Windows kann vor
einem unbekannten Herausgeber warnen: das Installationsprogramm ist noch nicht signiert.

## Aus dem Quellcode bauen

Erforderlich: CMake 3.16+, Visual Studio 2022 (Toolsets **v142** und **v143**), Python 3.12, das API
Development Kit der passenden Archicad-Version.

```powershell
# Befehlskatalog (nicht in git gespeichert, wird aus der Tapir-Dokumentation generiert)
python tools\fetch_catalog.py --tag 2.1.0

# eine Version (Archicad 27) nach plugins\NordLabAI.apx + Katalog + Lizenzen
powershell -ExecutionPolicy Bypass -File tools\build.ps1

# alle Versionen 27–30 nach dist\<ver>\NordLabAI-<ver>.apx
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1 -Only 27,28

# Installationsprogramm
powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
```

Details, die nicht verloren gehen dürfen:

- **v142** für DevKit 27/28, **v143** für 29/30; beim Wechsel des Toolsets wird der Build-Cache
  gelöscht.
- **C++20** für 29/30 (GSRoot), C++17 für 27/28.
- DevKit 30.3000 hat kein `CompileResources.py` — es wird aus 29 genommen (Variable
  `AC_RESOURCE_COMPILER`).
- **Ressourcen werden bei jedem Build zwangsweise neu kompiliert**: sonst bleibt im `.apx` ein altes
  Menü oder eine alte Palettenseite zurück.

## Prüfungen

```powershell
python tools\test_all.py      # 45 Prüfungen ohne Archicad
python tools\live_checks.py   # Prüfungen am laufenden Projekt über die JSON-API von Archicad
```

`test_all.py` prüft die Build-Artefakte, Katalog und Bezeichnungen, Rezepte, Szenarien, die Syntax
der Seiten, die Node-Testsuiten (`check_scenario_vars.js`, `check_journal.js`,
`check_command_labels.js`, `check_unsafe.js`), das Fehlen einer BOM in ausgelieferten JSON-Dateien
und die Lizenzdateien.

## Struktur

```
CMakeLists.txt          Build des Add-ins
src/                    C++: Menü, Paletten, JS-Brücke, Chat, eingebettete Befehls-Engine, Dokumente, Szenarien, Journal
RFIX/                   HTML-Paletten (app, settings, commands, scenario, help), UI-Kit, Ressourcen
RINT/NordLabAI.grc      Menü und Palettenbeschreibungen
catalog/                generierter Befehlskatalog (nicht in git gespeichert)
dist/<ver>/             gebaute .apx je Archicad-Version
installer/              WiX-MSI-Projekt und Registrierungsskript
tools/                  Build, Katalog, Bezeichnungen, Tests, Szenario-Paketierung, Installationsprogramm
docs/                   Wissen, Spezifikationen, Status, Versionshinweise
```

## Daten und Ordner

| Was | Wo |
|---|---|
| Einstellungen | `%APPDATA%\NordLabAI\settings.json` |
| Arbeitsbereiche und Journal | `%APPDATA%\NordLabAI\workspaces.jsonl`, `<Arbeitsbereich>\.nordlab\` |
| Szenarien, Anhänge, Exporte, Papierkorb | `Dokumente\NordLabAI\` |

## Lizenz

MIT — siehe [`LICENSE`](LICENSE). Drittanbieter-Komponenten und ihre Hinweise —
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md): Tapir Additional JSON Commands Add-On
(MIT, Enzyme APD), RapidJSON (MIT, Tencent), separate Bedingungen des Archicad API Development Kit
von Graphisoft.
