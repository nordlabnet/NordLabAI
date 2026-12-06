# NordLabAI

AI assistant inside Archicad 27–30: project chat, Archicad command catalog, scenario palettes,
documents and an action journal.

![NordLabAI palette](docs/app-preview.png)

> Project state — [`PROJECT_STATE.md`](PROJECT_STATE.md) ·
> catalog site state — [`docs/site-state.md`](docs/site-state.md) ·
> release notes — [`docs/release-notes-1.2.0.md`](docs/release-notes-1.2.0.md)

## What it does

- **Project chat** in four modes: Ask (read-only), Plan (step plan), Create (scenario
  development), Agent (command execution). Up to 50 steps per turn.
- **Catalog of 832 Archicad commands** with input and output schemas, examples and RU/EN/ES/DE labels.
- **Scenarios** — repeatable operations with parameters and their own palette; trial run, table,
  selection, `.nlscenario` package exchange.
- **Documents** — PDF, Excel, Word, PowerPoint, images; tables in CSV.
- **Journal and recipes** — what has already been executed, with which parameters, and how it ended.
- **Built-in help in Archicad** — a "Help" menu with the full guide and search across sections.
- **Links and paths in chat are clickable**: a URL opens in the browser, a path opens in Explorer.

## Requirements

| What | Why |
|---|---|
| Windows 10/11 x64 | the add-in is built for Windows |
| Archicad 27, 28, 29 or 30 | a separate `.apx` build for each version |
| Model key | DeepSeek or another OpenAI-compatible provider |

## Installation

Ready-made installer: `installer\out\NordLabAI-Setup-<version>.exe` (built by `tools\build-installer.ps1`).
It shows which Archicad 27–30 versions were found and which language they run in; tick the versions
you want the add-in registered for and press "Install". The wizard runs in Russian, English, German
or Spanish; when the language is not supported (or no Archicad is found) it uses English. For an
unattended install run `NordLabAI-Setup-<version>.exe /quiet` (registers every found version).

You can also install a package directly: `NordLabAI-<version>-ru.msi`, `-en.msi`, `-de.msi` or
`-es.msi`, for example when deploying through Group Policy. The wizard puts the files into
`C:\Program Files\NordLabAI\` and registers the add-in in every Archicad version it finds;
administrator rights are required. After installation: Archicad → **NordLab AI** menu →
"Settings" → provider, key, "Check".

The installer does not touch user data (`%APPDATA%\NordLabAI`, `Documents\NordLabAI`).

## Where the AI works

NordLab → Settings → **Where the AI works** offers four choices: **Claude subscription** (the
“Connect to Claude” button opens the NordLab extension in Claude Desktop; press Install there and
write in a **new** chat), **own API key** (chat in the palette), **another AI program** (ready MCP
settings for Claude Code, Cursor, VS Code, Windsurf, LM Studio) and **not sure yet**.

The easiest way for any AI program that can run commands on the computer: ask it to “read
`C:\Program Files\NordLabAI\docs\ai-setup.md` and connect NordLab” — step-by-step instructions
for the AI. Programs other than Claude Desktop need Node.js 22+ LTS. Windows may warn about an
unknown publisher: the installer is not code-signed yet.

## Building from source

Required: CMake 3.16+, Visual Studio 2022 (toolsets **v142** and **v143**), Python 3.12, the API Development
Kit of the matching Archicad version.

```powershell
# command catalog (not stored in git, generated from the Tapir documentation)
python tools\fetch_catalog.py --tag 2.1.0

# one version (Archicad 27) into plugins\NordLabAI.apx + catalog + licenses
powershell -ExecutionPolicy Bypass -File tools\build.ps1

# all versions 27–30 into dist\<ver>\NordLabAI-<ver>.apx
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1 -Only 27,28

# installer
powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
```

Details that must not be lost:

- **v142** for DevKit 27/28, **v143** for 29/30; when the toolset changes, the build cache is deleted.
- **C++20** for 29/30 (GSRoot), C++17 for 27/28.
- DevKit 30.3000 has no `CompileResources.py` — it is taken from 29 (the `AC_RESOURCE_COMPILER` variable).
- **Resources are recompiled forcibly** on every build: otherwise the `.apx` keeps an old
  menu or an old palette page.

## Checks

```powershell
python tools\test_all.py      # 45 checks without Archicad
python tools\live_checks.py   # checks on a live project through Archicad's JSON API
```

`test_all.py` checks build artifacts, the catalog and labels, recipes, scenarios, page syntax,
node suites (`check_scenario_vars.js`, `check_journal.js`, `check_command_labels.js`,
`check_unsafe.js`), the absence of a BOM in shipped JSON, and license files.

## Structure

```
CMakeLists.txt          add-in build
src/                    C++: menu, palettes, JS bridge, chat, embedded command engine, documents, scenarios, journal
RFIX/                   HTML palettes (app, settings, commands, scenario, help), UI kit, resources
RINT/NordLabAI.grc      menu and palette descriptions
catalog/                generated command catalog (not stored in git)
dist/<ver>/             built .apx files per Archicad version
installer/              WiX MSI project and registration script
tools/                  build, catalog, labels, tests, scenario packaging, installer
docs/                   knowledge, specs, state, release notes
```

## Data and folders

| What | Where |
|---|---|
| Settings | `%APPDATA%\NordLabAI\settings.json` |
| Workspaces and journal | `%APPDATA%\NordLabAI\workspaces.jsonl`, `<workspace>\.nordlab\` |
| Scenarios, attachments, exports, trash | `Documents\NordLabAI\` |

## License

MIT — see [`LICENSE`](LICENSE). Third-party components and their notices —
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md): Tapir Additional JSON Commands Add-On
(MIT, Enzyme APD), RapidJSON (MIT, Tencent), separate terms of the Archicad API Development Kit.
