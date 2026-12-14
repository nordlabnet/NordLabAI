# Screenshots for the website and guide

Put each picture in `src/assets/shots/<lang>/<name>.png` (`ru` = Archicad in Russian, plugin
language Russian; `en` = plugin language English, Archicad may stay Russian until an English
Archicad is available). `node build.mjs` lists what is still missing in `dist/shots-missing.txt`;
a missing English shot falls back to the Russian one.

Rules: Archicad 28, Windows scaling 100–125 %, PNG, width 1200–1600 px. Crop to the palette or
dialog unless the row says "window". No client names or real addresses: use the demo project
(a small 2–3 story building with walls, doors, windows, zones, named W-01…, D-01…). Close
notifications; light theme.

| name | what to show | where it is used |
|---|---|---|
| setup-window | NordLabAI Setup with Archicad versions ticked, before Install | guide/install |
| menu | window: Archicad menu bar with the NordLabAI menu open | guide/install |
| app-empty | Application palette, new dialog, Ask mode, welcome text | guide/first-steps |
| settings-connection | Settings → Connection, "In the NordLab chat" chosen, service list | guide/settings |
| settings-add-service | Settings → Connection, DeepSeek connected, "works · N models" | first-steps, settings |
| app-chat | Application palette after "How many windows are on the current story? Show width and height" in Ask: command lines + answer | home/features, chat, first-steps |
| agent-select | window: Agent mode, "Select these windows", windows selected on the floor plan | first-steps |
| confirm-card | the Run/Cancel card, e.g. "Delete the selected 14 elements" (press Cancel afterwards) | home, chat |
| model-picker | the model list opened above the input | chat |
| workspace-instructions | workspace instructions editor with an example text | chat |
| plan-panel | Plan mode, a task with steps in the right panel | chat |
| create-scenario | Create mode, scenario palette preview in the right panel | scenarios |
| scenario-palette | a scenario palette with parameters and a filled result table | features, scenarios |
| commands-palette | Scenarios menu → Commands tab, search "window" | commands |
| commands-form | a command selected, parameter form, Archicad's answer | commands |
| documents-attach | a PDF attached (document card) and the answer with items | documents |
| csv-result | an answer with the clickable path to a CSV in data\out | documents |
| settings-privacy | Settings → Privacy (search + documents) | documents |
| settings-folders | Settings → Folders after "Check / create" | settings |
| license-trial | Settings → License during the trial | license |
| license-activated | Settings → License after activating a test key | license |
| license-offline | Settings → License, offline section open, request code shown | license |
| claude-connect | Settings → Connection, "In another program", Claude Desktop selected | claude |
| claude-desktop | window: Claude Desktop answering a NordLab task next to Archicad | claude |
| gdl-object-3d | 3D: the GDL chair and table Claude wrote through CreateLibraryParts | showcase |
| gdl-object-variant | 3D: the same objects with other parameter values | showcase |
| gdl-object-plan | floor plan symbols of the GDL chair and table | showcase |
| gdl-object-params | Object Settings of the GDL chair with its own parameters (en only) | showcase |
| house-3d | 3D: the two-storey house built from scratch through NordLab commands (3600×2100) | showcase |
| house-plan-ground | ground floor plan of that house with rooms and furniture (about 2×) | showcase |
| house-plan-upper | upper floor plan of that house | showcase |
| house-furniture-3d | 3D inside: kitchen and the GDL dining set (3600×2100) | showcase |
| render-exterior | PhotoRender of the house with CC0 textures installed through NordLab (2400×1400) | showcase |
| render-dining | PhotoRender inside: marble table, chrome and leather chairs, herringbone parquet (2400×1400) | showcase |
| textures-library | Surfaces dialog: an NL surface whose texture was downloaded and installed by NordLab (en only) | showcase |

Texture credits for the renders: see `CREDITS-textures.md`.

Still missing (2026-12-14):
- en/license-trial, en/license-offline: the test PC is activated, and these need a computer without a license (the ru shots are used meanwhile).
- en/claude-desktop: Claude Desktop shows the owner's account; take it on a clean demo account.
- ru/setup-window: needs Setup run in Russian (installer, admin prompt).
- Note: the NordLabAI menu items are greyed out while the 3D window is active; switch to a floor plan first.
