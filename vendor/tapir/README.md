# Tapir command engine (vendored)

<!-- tapir: 2.1.0 (aa488ea, 2026-12-03) -->
Upstream: https://github.com/ENZYME-APD/tapir-archicad-automation
Version:  2.1.0, commit aa488ea (2026-12-03)
License:  MIT (see LICENSE in this folder; THIRD_PARTY_NOTICES.md lists what it does not cover)

`Sources/` is `archicad-addon/Sources` of the Tapir Additional JSON Commands Add-On:
the command classes (`*Commands.cpp`), their base (`CommandBase.*`), and the
registration code in `AddOnMain.cpp`.

It is vendored so that these commands are compiled into the NordLabAI add-on and
registered from our own `Initialize`. Archicad's built-in JSON API on
127.0.0.1:19723 then serves them under the `NordLabCommand` namespace, without a
separate Tapir `.apx`.

## How it is wired in

- `src/NordLabTapirEngine.cpp` is generated from `Sources/AddOnMain.cpp` by
  `python tools/gen_tapir_engine.py`: every command group of Tapir's `Initialize`,
  without the menus, palettes, Script Manager, share dialog and version check.
- `tools/engine_exclude.json` lists the commands that are not registered (they open
  Tapir's own dialogs, whose resources NordLabAI does not have). 832 of 836 are.
- `CMakeLists.txt` compiles `Sources/*.cpp` except `AddOnMain.cpp` and Tapir's UI files.
- The catalogue (`catalog/`, from `python tools/fetch_catalog.py --tag 2.1.0`) must
  describe exactly this engine: `python tools/check_engine_catalog.py` checks it.

## Local changes to the upstream sources

1. `CommandBase.cpp`: `CommandNamespace` is `NordLabCommand`.
2. `CommandBase.cpp`: `GetSchemaDefinitions` returns nothing unless
   `NORDLAB_ARCHICAD_SCHEMA_DEFINITIONS` is defined. Archicad then does not check the
   `$ref` parts of a request (the palette and the MCP server check them against the
   catalogue). With 26d4b7a, computing the definitions blocked command registration
   on Archicad 27. To try Tapir 2.1.0's way, define the macro for the build **and** add
   `Sources/RFIX/Images/CommonSchemaDefinitions.json` to `RFIX/` as
   `'FILE' 32001 "" { "CommonSchemaDefinitions.json" }` in `RFIX/NordLabAIFix.grc`;
   the generated `RegisterCommand` then installs commands through
   `InstallArchicadSchemaCommand`, as Tapir does. Test on Archicad 27 first.
3. `MEPPreferenceTableRowCommands.cpp`, `DeleteMEPPreferenceTableRows`: the lambda takes
   `auto& modifier` instead of `typename TableT::Modifier& modifier` (MSVC).
4. `MEPCommands.cpp`, `GetDetailsOfMEPElement`: with `NORDLAB_MEP_DELAYLOAD` (set by
   CMakeLists.txt for Archicad 28, where MEPAPI.dll is delay-loaded) the routing segment and
   node checks call `RoutingSegment::Get` / `RoutingNode::Get` instead of comparing with the
   `*RoutingSegmentID` / `*RoutingNodeID` data symbols, which delay-load cannot import
   (LNK1194).

## Updating

1. Copy `archicad-addon/Sources`, `README.md` (as `README-upstream.md`), `LICENSE` and
   `THIRD_PARTY_NOTICES.md` of the new tag over this folder.
2. Re-apply the four changes above (`git diff` of this folder shows them).
3. Update the marker comment at the top of this file.
4. `python tools/gen_tapir_engine.py`, `python tools/fetch_catalog.py --tag <tag>`,
   `python tools/check_engine_catalog.py`, then build and test on a live Archicad 27.
