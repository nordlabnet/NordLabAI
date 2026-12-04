"""Build the Tapir command catalog shipped inside the plugin folder.

    python tools/fetch_catalog.py --tag 2.1.0

Produces under catalog/:
    meta.json              version info of the catalog
    index.json             [{n,g,d,i}] name/group/description/hasInput - for search
    commands/<Name>.json   resolved input + output schema, example, docsUrl

The published document ships an outputSchema per command as well: it is what a
scenario step stores under "as", so the model can see the field names of a
response instead of guessing them ({{found.elements}}).

The commands in tools/engine_exclude.json are left out: the embedded engine
does not register them, and the catalogue must list exactly what it serves.
The tag must be the one vendor/tapir was taken from (tools/check_engine_catalog.py).
"""

import argparse
import json
import os
import re
import urllib.request

REPO = "ENZYME-APD/tapir-archicad-automation"
RAW = "https://raw.githubusercontent.com/%s/%s/docs/commands.json"
# From Tapir 2.1.0 docs/commands.json is an index (format version 2): the schemas
# live in one file per command group, docs/commands/<slug>.json.
RAW_GROUP = "https://raw.githubusercontent.com/%s/%s/docs/commands/%s.json"


def fetch_json(url):
    print("fetching", url)
    req = urllib.request.Request(url, headers={"User-Agent": "nordlab"})
    with urllib.request.urlopen(req, timeout=180) as resp:
        return json.loads(resp.read().decode("utf-8"))


def load_commands(tag):
    """Every command with the schema definitions its $refs point into.

    Returns (top-level document, [(command, definitions)]).
    """
    doc = fetch_json(RAW % (REPO, tag))
    if "schemaDefinitions" in doc or not doc.get("groups"):
        defs = doc.get("schemaDefinitions") or {}
        return doc, [(cmd, defs) for cmd in doc.get("commands") or []]

    pairs = []
    for group in doc["groups"]:
        part = fetch_json(RAW_GROUP % (REPO, tag, group["slug"]))
        defs = part.get("schemaDefinitions") or {}
        pairs.extend((cmd, defs) for cmd in part.get("commands") or [])
    listed = {c.get("name") for c in doc.get("commands") or []}
    got = {c.get("name") for c, _ in pairs}
    if listed and listed != got:
        raise SystemExit("group files do not match the index: missing %s, extra %s"
                         % (sorted(listed - got)[:5], sorted(got - listed)[:5]))
    return doc, pairs


def resolve_refs(schema, defs, seen=None):
    """Inline definition references so a single command file is self-contained.

    The published document uses two spellings:
        {"$ref": "#/$defs/Name"}   and   {"$ref": "#/Name"}
    Both point into schemaDefinitions.
    """
    if seen is None:
        seen = set()

    if isinstance(schema, dict):
        ref = schema.get("$ref")
        if isinstance(ref, str) and ref.startswith("#/"):
            name = ref[2:]
            if name.startswith("$defs/"):
                name = name[len("$defs/"):]
            if "/" in name:
                name = name.rsplit("/", 1)[-1]

            if name in seen or name not in defs:
                return {}
            return resolve_refs(defs[name], defs, seen | {name})

        return {k: resolve_refs(v, defs, seen) for k, v in schema.items()}

    if isinstance(schema, list):
        return [resolve_refs(v, defs, seen) for v in schema]

    return schema


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tag", default="2.1.0", help="Tapir release tag of vendor/tapir, e.g. 2.1.0")
    ap.add_argument("--out", default=None, help="output folder (default: <repo>/catalog)")
    args = ap.parse_args()

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = args.out or os.path.join(root, "catalog")
    cmds_dir = os.path.join(out_dir, "commands")
    os.makedirs(cmds_dir, exist_ok=True)

    doc, pairs = load_commands(args.tag)
    print("commands:", len(pairs), "format:", doc.get("version"))

    with open(os.path.join(root, "tools", "engine_exclude.json"), encoding="utf-8") as fh:
        excluded = sorted(c["name"] for c in json.load(fh)["commands"])
    pairs = [(c, d) for c, d in pairs if c.get("name") not in excluded]

    index = []
    written = 0
    skipped = []

    for cmd, defs in pairs:
        name = cmd.get("name") or ""
        if not re.fullmatch(r"[A-Za-z0-9_]+", name):
            skipped.append(name)
            continue

        input_schema = cmd.get("inputSchema")
        resolved = resolve_refs(input_schema, defs) if input_schema else None

        output_schema = cmd.get("outputSchema")
        resolved_output = resolve_refs(output_schema, defs) if output_schema else None

        entry = {
            "name": name,
            "group": cmd.get("group"),
            "description": cmd.get("description"),
            "tapirVersion": cmd.get("version"),
            "inputSchema": resolved,
            "outputSchema": resolved_output,
            "example": (cmd.get("example") or {}).get("code"),
            "docsUrl": cmd.get("docsUrl"),
        }

        with open(os.path.join(cmds_dir, name + ".json"), "w", encoding="utf-8") as fh:
            json.dump(entry, fh, ensure_ascii=False, indent=1)
        written += 1

        index.append({
            "n": name,
            "g": cmd.get("group") or "",
            "d": (cmd.get("description") or "").strip(),
            "i": 1 if resolved else 0,
        })

    # Files of commands this catalogue no longer has (an older tag, an excluded command).
    keep = {e["n"] + ".json" for e in index}
    for f in os.listdir(cmds_dir):
        if f.endswith(".json") and f not in keep:
            os.remove(os.path.join(cmds_dir, f))

    with open(os.path.join(out_dir, "index.json"), "w", encoding="utf-8") as fh:
        json.dump(index, fh, ensure_ascii=False, separators=(",", ":"))

    meta = {
        "tapirTag": args.tag,
        "formatVersion": doc.get("version"),
        "catalogVersion": doc.get("version"),
        "archicadVersions": doc.get("archicadVersions"),
        # Tapir documents its own namespace; the embedded engine registers NordLabCommand.
        "howToCall": dict(doc.get("howToCall") or {}, commandNamespace="NordLabCommand"),
        "commandCount": written,
        "excluded": excluded,
        # The catalog is a derived copy of Tapir's docs/commands.json, which is
        # MIT licensed; keep the notice with the data we redistribute.
        "source": "https://github.com/%s (docs/commands.json, tag %s)" % (REPO, args.tag),
        "license": "MIT",
        "copyright": "Copyright (c) 2024 Enzyme APD",
    }
    with open(os.path.join(out_dir, "meta.json"), "w", encoding="utf-8") as fh:
        json.dump(meta, fh, ensure_ascii=False, indent=1)

    total = sum(
        os.path.getsize(os.path.join(cmds_dir, f)) for f in os.listdir(cmds_dir)
    )
    print("written commands:", written, "skipped:", skipped[:5])
    print("index.json:", os.path.getsize(os.path.join(out_dir, "index.json")), "bytes")
    print("commands/:", total, "bytes in", len(os.listdir(cmds_dir)), "files")


if __name__ == "__main__":
    main()
