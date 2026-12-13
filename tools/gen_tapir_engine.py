"""Generate src/NordLabTapirEngine.cpp from the vendored Tapir AddOnMain.cpp.

    python tools/gen_tapir_engine.py            # write src/NordLabTapirEngine.cpp
    python tools/gen_tapir_engine.py --check    # exit 1 if the file is out of date
    python tools/gen_tapir_engine.py --list     # print the registered command names

Tapir's Initialize() registers every JSON command group by group, between the
palette set-up and the GitHub version check. This script takes exactly those
group blocks, drops the commands in tools/engine_exclude.json (they need Tapir's
own dialogs), and wraps each group in a function of its own. Tapir's menus,
palettes, Script Manager, share dialog and version check stay out.

Run it after every update of vendor/tapir, then refresh the catalogue with
tools/fetch_catalog.py for the same tag: tools/check_engine_catalog.py checks
that the two list the same commands.
"""

import argparse
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDON_MAIN = os.path.join(ROOT, "vendor", "tapir", "Sources", "AddOnMain.cpp")
OUT = os.path.join(ROOT, "src", "NordLabTapirEngine.cpp")
EXCLUDE = os.path.join(ROOT, "tools", "engine_exclude.json")
README = os.path.join(ROOT, "vendor", "tapir", "README.md")

# Headers of Tapir's own UI. No command source includes them (checked when 2.1.0 was vendored),
# and CMakeLists.txt does not compile their .cpp files.
UI_HEADERS = {
    "AboutDialog.hpp", "TapirPalette.hpp", "ScriptUIPalette.hpp", "ScriptManager.hpp",
    "VersionChecker.hpp", "ShareDialog.hpp", "ScriptRunResults.hpp", "WebLinks.hpp",
    "MarketplaceInstalls.hpp",
}

REGISTER_RE = re.compile(r"RegisterCommand<(\w+)>\s*\(")
BLOCK_START_RE = re.compile(r"^    \{ // (.+?)\s*$")
GROUP_RE = re.compile(r'^        CommandGroup (\w+) \("([^"]+)"\);\s*$')


def load_exclude():
    with open(EXCLUDE, encoding="utf-8") as fh:
        return {c["name"]: c["reason"] for c in json.load(fh)["commands"]}


def upstream_tag():
    """The Tapir version the vendored sources are, from vendor/tapir/README.md."""
    try:
        text = open(README, encoding="utf-8").read()
    except OSError:
        return "?"
    m = re.search(r"<!-- tapir: (.+?) -->", text)
    return m.group(1).strip() if m else "?"


def parse(text):
    """Returns (includes, [group]) where group = {title, var, name, commands:[(class, lines)]}."""
    lines = text.splitlines()
    includes = [m.group(1) for m in (re.match(r'#include "([^"]+)"', l) for l in lines) if m]

    init = next(i for i, l in enumerate(lines) if l.startswith("GSErrCode Initialize"))
    groups = []
    i = init
    while i < len(lines):
        m = BLOCK_START_RE.match(lines[i])
        if not m or i + 1 >= len(lines) or not GROUP_RE.match(lines[i + 1]):
            if lines[i] == "}":           # end of Initialize
                break
            i += 1
            continue
        g = GROUP_RE.match(lines[i + 1])
        end = lines.index("    }", i + 2)
        body = lines[i + 2:end]
        if body[-1].strip() != "AddCommandGroup (%s);" % g.group(1):
            raise SystemExit("unexpected end of group %s" % g.group(2))
        body = body[:-1]
        if any(l.lstrip().startswith("#") for l in body):
            raise SystemExit("preprocessor line in group %s: handle it in the generator" % g.group(2))
        # split the body into one statement per RegisterCommand call
        commands = []
        cur = None
        for l in body:
            r = REGISTER_RE.search(l)
            if r:
                cur = [r.group(1), [l]]
                commands.append(cur)
            elif cur is not None:
                cur[1].append(l)
            elif l.strip():
                raise SystemExit("unexpected line in group %s: %s" % (g.group(2), l))
        for c, ls in commands:
            if not re.match(r"\s*%s\s*," % re.escape(g.group(1)), ls[1] if len(ls) > 1 else ""):
                raise SystemExit("command %s is not registered into group %s" % (c, g.group(2)))
        groups.append({"title": m.group(1), "var": g.group(1), "name": g.group(2), "commands": commands})
        i = end + 1
    if not groups:
        raise SystemExit("no command groups found in AddOnMain.cpp")
    return includes, groups


def source_names():
    """Command class -> the name its GetName() returns, where the sources spell it out."""
    names = {}
    src = os.path.dirname(ADDON_MAIN)
    for f in sorted(os.listdir(src)):
        if f.endswith(".cpp"):
            text = open(os.path.join(src, f), encoding="utf-8", errors="replace").read()
            for cls, name in re.findall(r'GS::String\s+(\w+)::GetName\s*\(\)\s*const\s*\{\s*return\s+"(\w+)"\s*;', text):
                names[cls] = name
    return names


NAMES = {}


def command_name(cls):
    """Mostly the class name without "Command"; AddElementNotificationClientCommand is SetElementNotificationClient."""
    if not NAMES:
        NAMES.update(source_names())
    if cls in NAMES:
        return NAMES[cls]
    return cls[:-len("Command")] if cls.endswith("Command") else cls


HEADER = """\
// *****************************************************************************
// NordLabAI - the Tapir command engine, compiled into this add-on.
//
// GENERATED by tools/gen_tapir_engine.py from vendor/tapir/Sources/AddOnMain.cpp
// (Tapir {tag}). Do not edit by hand: change the generator and run it again.
//
// The command classes and the registration list come from the MIT-licensed Tapir
// Additional JSON Commands Add-On (see vendor/tapir). Archicad's built-in JSON API
// on 127.0.0.1:19723 serves exactly the commands an add-on registers, so with this
// file NordLabAI does not need a separately installed Tapir .apx.
//
// {count} commands in {groups} groups. Left out (tools/engine_exclude.json):
{excluded}// *****************************************************************************

"""

TEMPLATE = """\
// Every command goes through the license check (src/NordLabLicenseGate.cpp).
GSErrCode NordLabInstallLicensedCommand (GS::Owner<API_AddOnCommand> command);

namespace {

template <typename CommandType>
GSErrCode RegisterCommand (CommandGroup& group, const GS::UniString& version, const GS::UniString& description)
{
	GS::Owner<CommandType> command = GS::NewOwned<CommandType> ();
	const GS::String commandName = command->GetName ();
	group.commands.push_back (CommandInfo (
		commandName,
		description,
		version,
		command->GetInputParametersSchema (),
		command->GetRawResponseSchema ()));

#ifdef NORDLAB_ARCHICAD_SCHEMA_DEFINITIONS
	// Tapir's way: Archicad gets the common definitions and checks the $ref parts of a request.
	// Needs the 'FILE' 32001 resource with CommonSchemaDefinitions.json (see vendor/tapir/README.md).
	GSErrCode err = NordLabInstallLicensedCommand (GS::NewOwned<ArchicadSchemaCommand> (command.Pass ()));
#else
	// Archicad checks the request against the command's own schema only; the palette and the MCP
	// server check the $ref parts. This is how the engine registered on Archicad 27 before 2.1.0.
	GSErrCode err = NordLabInstallLicensedCommand (command.Pass ());
#endif
	if (err != NoError) {
		// Same call as Tapir's: a failed registration can crash Archicad later, at the first JSON call.
		ACAPI_WriteReport (GS::UniString ("NordLabAI: command %s was not registered (error %d)"), false, commandName.ToCStr (), static_cast<int> (err));
		return err;
	}
	return NoError;
}

} // namespace

"""

FOOTER_START = """\
GSErrCode NordLabRegisterTapirCommands ()
{
	GSErrCode err = NoError;

	RegisterTapirNotificationBubble ();
	err |= InstallProjectEventHandler ();
	ApplyDialogAutoCloseFromEnvironment ();

"""

FOOTER_END = """
	return err;
}

// Called from FreeData: deletes the files of the element states CaptureElementState still holds.
void NordLabReleaseTapirEngine ()
{
	ReleaseAllElementStates ();
}
"""


def generate(text, exclude):
    includes, groups = parse(text)
    names = [command_name(c) for g in groups for c, _ in g["commands"]]
    missing = sorted(set(exclude) - set(names))
    if missing:
        raise SystemExit("engine_exclude.json names commands Tapir does not have: %s" % missing)

    kept = [i for i in includes if i not in UI_HEADERS]
    if "ElementChangeTrackingCommands.hpp" not in kept:
        kept.append("ElementChangeTrackingCommands.hpp")

    out = []
    registered = []
    funcs = []
    for n, g in enumerate(groups, 1):
        body = [l for c, ls in g["commands"] if command_name(c) not in exclude for l in ls]
        cmds = [command_name(c) for c, _ in g["commands"] if command_name(c) not in exclude]
        if not cmds:
            continue
        registered.extend(cmds)
        fname = "RegisterGroup%d" % n
        funcs.append(fname)
        out.append("// %s: %d commands\n" % (g["name"], len(cmds)))
        out.append("static GSErrCode %s ()\n{\n\tGSErrCode err = NoError;\n" % fname)
        out.append('\tCommandGroup %s ("%s");\n' % (g["var"], g["name"]))
        out.append("\n".join(l[4:] if l.startswith("    ") else l for l in body) + "\n")
        out.append("\tAddCommandGroup (%s);\n\treturn err;\n}\n\n" % g["var"])

    excluded = "".join("//   %s - %s\n" % (k, v) for k, v in sorted(exclude.items()))
    head = HEADER.format(tag=upstream_tag(), count=len(registered), groups=len(funcs), excluded=excluded)
    inc = "".join('#include "%s"\n' % i for i in kept) + '#include "NordLabDiag.hpp"\n\n'
    calls = "".join("\terr |= %s ();\n" % f for f in funcs)
    text = head + inc + TEMPLATE + "".join(out) + FOOTER_START + calls + FOOTER_END
    return text.replace("\r\n", "\n"), registered


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="fail if the generated file is out of date")
    ap.add_argument("--list", action="store_true", help="print the registered command names")
    args = ap.parse_args()

    with open(ADDON_MAIN, encoding="utf-8") as fh:
        text, registered = generate(fh.read(), load_exclude())

    if args.list:
        print("\n".join(registered))
        return 0
    if len(set(registered)) != len(registered):
        raise SystemExit("a command is registered twice")
    if args.check:
        try:
            current = open(OUT, encoding="utf-8").read().replace("\r\n", "\n")
        except OSError:
            current = ""
        if current != text:
            print("src/NordLabTapirEngine.cpp is out of date: run python tools/gen_tapir_engine.py")
            return 1
        print("engine source up to date:", len(registered), "commands")
        return 0
    with open(OUT, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)
    print("wrote", os.path.relpath(OUT, ROOT), "-", len(registered), "commands")
    return 0


if __name__ == "__main__":
    sys.exit(main())
