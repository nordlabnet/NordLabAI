# NordLab: instructions for an AI assistant to connect to Archicad

> **For the user.** Open your AI program that can run commands on this computer
> (Claude Desktop, Claude Code, Cursor, VS Code with Copilot, Windsurf) and write:
> "Read C:\Program Files\NordLabAI\docs\ai-setup.md and connect NordLab to this program."
> The assistant does the rest and asks before installing anything.
> (Russian version: ai-setup.ru.md next to this file.)

---

## For the AI assistant

You are connecting NordLab, the MCP server of the NordLabAI add-on for Archicad 27–30, to the
program the user works in. Afterwards you (or the AI in that program) get the tools
`archicad_status`, `find_commands`, `get_command`, `run_command`, `find_recipes`, `read_journal`
and `select_archicad`, and can work with the open Archicad project through them.

Rules:
- Answer in the user's language, briefly and without jargon: they are an architect, not a programmer.
- Before installing a program or changing a settings file, say what you are going to do and
  wait for consent.
- Do not touch other MCP servers in settings files: only add or update the `nordlab` entry.
  Save a copy next to the file (`<name>.bak`) before editing it.
- Change nothing in the Archicad project: use read-only commands for checks.
- If a step fails, explain in plain words what is wrong and what to do; do not repeat the same
  attempt in a loop.

### Step 1. Find NordLabAI

Read the install folder from the registry, `HKLM\Software\NordLab\NordLabAI`, value `InstallDir`.
If it is missing, use `C:\Program Files\NordLabAI`. Below this folder is called `<NordLabAI>`.

```powershell
(Get-ItemProperty 'HKLM:\Software\NordLab\NordLabAI' -ErrorAction SilentlyContinue).InstallDir
```

It must contain:
- `<NordLabAI>\apx\NordLabAI.mcpb`: the extension for Claude Desktop;
- `<NordLabAI>\mcp\server\index.js`: the server for all other programs;
- `<NordLabAI>\apx\catalog\index.json`: the command catalogue.

If the folder is missing, NordLabAI is not installed: ask the user to run `NordLabAI-Setup-<version>.exe`.

### Step 2. Find out which program the user works in

Usually it is the program you are running in. If unclear, ask. Then follow the matching section.

#### Claude Desktop (regular chat)

No Node.js needed: Claude Desktop brings its own.

1. Open the extension: `Start-Process "<NordLabAI>\apx\NordLabAI.mcpb"`.
2. Ask the user to press Install in the Claude Desktop window.
3. Go to step 4.

#### All other programs: Node.js first

The server runs on Node.js. Check the version:

```powershell
node --version
```

A supported LTS line, **22 or newer**, is needed. If Node is missing or older than 22, offer to
install the current LTS:

```powershell
winget install --id OpenJS.NodeJS.LTS -e --accept-package-agreements --accept-source-agreements
```

Without `winget` (for example on Windows Server), download the LTS installer (.msi, x64) from
https://nodejs.org/en/download and run it. Afterwards open a new terminal window: the old one may
not find `node`. Tell the user that Node.js does not update itself and should be updated now
and then (`winget upgrade OpenJS.NodeJS.LTS`).

The server command is the same everywhere:

- command: `node`
- args: `["<NordLabAI>\\mcp\\server\\index.js"]`

#### Claude Code

```powershell
claude mcp add --scope user nordlab -- node "<NordLabAI>\mcp\server\index.js"
```

#### Cursor

File `%USERPROFILE%\.cursor\mcp.json`, add under `mcpServers`:

```json
{ "mcpServers": { "nordlab": { "command": "node", "args": ["C:\\Program Files\\NordLabAI\\mcp\\server\\index.js"] } } }
```

#### VS Code (GitHub Copilot)

File `%APPDATA%\Code\User\mcp.json`, add under `servers`:

```json
{ "servers": { "nordlab": { "type": "stdio", "command": "node", "args": ["C:\\Program Files\\NordLabAI\\mcp\\server\\index.js"] } } }
```

Copilot Chat must be in Agent mode.

#### Windsurf

File `%USERPROFILE%\.codeium\windsurf\mcp_config.json`, same format as Cursor (`mcpServers`).
Then press Refresh in Settings → Cascade → MCP Servers.

#### LM Studio

File `%USERPROFILE%\.lmstudio\mcp.json`, same format as Cursor (`mcpServers`). The model must
support tool use. Warn the user that small local models struggle with hundreds of Archicad commands.

#### Another program

If it supports MCP over stdio, find its MCP settings file and add the same `nordlab` entry
(command `node`, args with the path to `index.js`).

### Step 3. Check Archicad

1. Archicad 27–30 must be running with a project open.
2. Find its JSON interface: ports 19723–19744, POST to `http://127.0.0.1:<port>`.
   ```powershell
   $b = '{"command":"API.IsAlive"}'
   19723..19744 | % { try { $r = Invoke-RestMethod -Uri "http://127.0.0.1:$_" -Method Post -Body $b -TimeoutSec 2; "$_ $($r.succeeded)" } catch {} }
   ```
3. Check that the add-on is loaded:
   ```powershell
   $b = '{"command":"API.ExecuteAddOnCommand","parameters":{"addOnCommandId":{"commandNamespace":"NordLabCommand","commandName":"GetAddOnVersion"},"addOnCommandParameters":{}}}'
   Invoke-RestMethod -Uri "http://127.0.0.1:19723" -Method Post -Body $b
   ```
   - No answer on any port: Archicad is not running.
   - `IsAlive` answers but `GetAddOnVersion` fails: the add-on is not loaded. Ask the user to open
     Options → Add-On Manager in Archicad and check that NordLabAI is listed and enabled;
     if it is not there, reinstall NordLabAI.

### Step 4. Finish

1. Tell the user to restart the program or start a **new** chat or session: MCP tools are
   picked up only at start.
2. In the new chat they write: "Check the Archicad status through NordLab". The
   `archicad_status` tool should run and show the Archicad version, the project and that the
   NordLab commands were found.
3. If `archicad_status` warns about Node.js, offer to update Node (step 2).

### If something is wrong

| Symptom | What to do |
|---|---|
| No `nordlab` tools | New session or restart the program; check the settings file for JSON errors |
| `node` not found | Install Node.js LTS, then open a new terminal or restart the program |
| "Archicad is not running" | Start Archicad with a project |
| "NordLabAI add-on is not loaded" | Archicad Add-On Manager; reinstall NordLabAI if needed |
| Catalogue not found | `<NordLabAI>\apx\catalog` is missing: reinstall NordLabAI |
