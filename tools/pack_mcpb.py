"""Pack the NordLab MCP server into a Claude Desktop extension (.mcpb).

    python tools/pack_mcpb.py                 # -> dist/NordLabAI.mcpb
    python tools/pack_mcpb.py --out some.mcpb

The bundle is a zip: manifest.json, server/*.js and catalog/ (index, commands,
labels, glossary, meta + the curated recipes.json and unsafe_commands.json from
tools/). Claude Desktop runs it with its own Node, so the user installs nothing.
Run tools/fetch_catalog.py first: catalog/ is generated and not kept in git.
"""

import argparse
import json
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MCP = os.path.join(ROOT, "mcp")
CATALOG = os.path.join(ROOT, "catalog")
CATALOG_FILES = ("index.json", "meta.json", "labels.json", "glossary.json")
SIDECARS = ("recipes.json", "unsafe_commands.json")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "dist", "NordLabAI.mcpb"))
    args = ap.parse_args()

    if not os.path.exists(os.path.join(CATALOG, "index.json")):
        sys.exit("catalog/ is missing - run: python tools/fetch_catalog.py --tag 2.1.0")

    with open(os.path.join(MCP, "manifest.json"), encoding="utf-8") as fh:
        manifest = json.load(fh)

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    count = 0
    with zipfile.ZipFile(args.out, "w", zipfile.ZIP_DEFLATED) as zf:
        zf.write(os.path.join(MCP, "manifest.json"), "manifest.json")
        count += 1
        for name in sorted(os.listdir(os.path.join(MCP, "server"))):
            if name.endswith(".js"):
                zf.write(os.path.join(MCP, "server", name), "server/" + name)
                count += 1
        for name in CATALOG_FILES:
            path = os.path.join(CATALOG, name)
            if os.path.exists(path):
                zf.write(path, "catalog/" + name)
                count += 1
            elif name != "meta.json":
                print("warning: catalog/%s not found - search in ru/es/de will be weaker" % name)
        for name in SIDECARS:
            zf.write(os.path.join(ROOT, "tools", name), "catalog/" + name)
            count += 1
        commands = os.path.join(CATALOG, "commands")
        for name in sorted(os.listdir(commands)):
            if name.endswith(".json"):
                zf.write(os.path.join(commands, name), "catalog/commands/" + name)
                count += 1
        for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
            zf.write(os.path.join(ROOT, name), name)
            count += 1

    size = os.path.getsize(args.out)
    print("%s %s: %d files, %d bytes" % (manifest["name"], manifest["version"], count, size))
    print("->", args.out)


if __name__ == "__main__":
    main()
