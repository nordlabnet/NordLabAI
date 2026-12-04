# Tapir command engine (vendored)

Upstream: https://github.com/ENZYME-APD/tapir-archicad-automation
Commit:   26d4b7a (2026-11-10, 2.0.0 + 148 commits, before 2.0.1)
License:  MIT (see LICENSE in this folder)

`Sources/` is the add-on source tree of the Tapir Additional JSON Commands Add-On:
the command classes (`*Commands.cpp`), their base (`CommandBase.*`), and the
registration code in `AddOnMain.cpp`.

It is vendored so that these commands can be compiled into the NordLabAI add-on
and registered from our own `RegisterInterface`/`Initialize`. Archicad's built-in
JSON API on 127.0.0.1:19723 then serves them without a separate Tapir `.apx`.
Compiled into NordLabAI by src/NordLabTapirEngine.cpp. Local changes: the
namespace (NordLabCommand) and CommandBase::GetSchemaDefinitions, which returns
nothing (see the comment there), so Archicad does not check $ref parts of a request:
the palette and the MCP server check parameters against the catalogue instead.
