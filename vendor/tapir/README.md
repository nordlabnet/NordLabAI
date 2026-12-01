# Tapir command engine (vendored)

Upstream: https://github.com/ENZYME-APD/tapir-archicad-automation
Commit:   26d4b7a (2025-11-10)
License:  MIT (see LICENSE in this folder)

`Sources/` is the add-on source tree of the Tapir Additional JSON Commands Add-On:
the command classes (`*Commands.cpp`), their base (`CommandBase.*`), and the
registration code in `AddOnMain.cpp`.

It is vendored so that these commands can be compiled into the NordLabAI add-on
and registered from our own `RegisterInterface`/`Initialize`. Archicad's built-in
JSON API on 127.0.0.1:19723 then serves them without a separate Tapir `.apx`.
Not compiled yet - the build integration is the next step.
