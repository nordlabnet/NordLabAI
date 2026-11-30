"""Pack a scenario folder into a single .nlscenario file (zip + manifest).

    python tools/pack_scenario.py <scenario-folder> [--out <dir>]
    python tools/pack_scenario.py --all [--out <dir>]

A package is what people share and what the cloud catalogue stores:

    manifest.json   id, version, title, summary, effects, files[] with sha256 and bytes
    scenario.json   the manifest the palette runs
    ui.html         optional custom page
    README.md       optional description

The palette keeps working with the folder itself; the package is only transport.
"""

import argparse
import hashlib
import io
import json
import os
import sys
import time
import zipfile

FORMAT = "nlscenario/1"
DEFAULT_ROOT = os.path.join(os.path.expanduser("~"), "OneDrive", "Документы", "NordLabAI", "scenarios")


def sha256_of(data):
    return hashlib.sha256(data).hexdigest()


def read_json(path):
    with io.open(path, encoding="utf-8") as handle:
        return json.load(handle)


def collect(folder):
    """Files that belong to the package, in a stable order."""
    names = []
    for name in ("scenario.json", "ui.html", "README.md"):
        if os.path.exists(os.path.join(folder, name)):
            names.append(name)
    return names


def build(folder, out_dir):
    scenario_path = os.path.join(folder, "scenario.json")
    if not os.path.exists(scenario_path):
        return None, "scenario.json is missing"
    scenario = read_json(scenario_path)

    scenario_id = str(scenario.get("id") or os.path.basename(folder))
    version = str(scenario.get("version") or "1.0.0")
    if scenario_id != os.path.basename(folder):
        print(f"  note: folder is {os.path.basename(folder)!r}, scenario id is {scenario_id!r}")

    files = []
    blobs = {}
    for name in collect(folder):
        with open(os.path.join(folder, name), "rb") as handle:
            data = handle.read()
        blobs[name] = data
        files.append({"path": name, "sha256": sha256_of(data), "bytes": len(data)})

    manifest = {
        "format": FORMAT,
        "id": scenario_id,
        "version": version,
        "title": scenario.get("title") or scenario_id,
        "summary": (scenario.get("description") or "").strip()[:400],
        "effects": scenario.get("effects") or "read",
        "tapirVersion": str(scenario.get("tapirVersion") or "2.0.0"),
        "author": scenario.get("author") or "",
        "createdWith": scenario.get("createdWith") or "NordLabAI",
        "created": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "files": files,
    }
    commands = []
    for step in scenario.get("steps") or []:
        command = step.get("command")
        if command and command not in commands:
            commands.append(command)
    manifest["commands"] = commands
    manifest["params"] = len(scenario.get("params") or [])
    manifest["steps"] = len(scenario.get("steps") or [])

    os.makedirs(out_dir, exist_ok=True)
    target = os.path.join(out_dir, f"{scenario_id}-{version}.nlscenario")
    manifest_bytes = json.dumps(manifest, ensure_ascii=False, indent=1).encode("utf-8")

    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("manifest.json", manifest_bytes)
        for name, data in blobs.items():
            archive.writestr(name, data)

    return target, None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", nargs="?")
    parser.add_argument("--all", action="store_true", help="pack every scenario under --root")
    parser.add_argument("--root", default=DEFAULT_ROOT)
    parser.add_argument("--out", default=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                                      "dist", "scenarios"))
    args = parser.parse_args()

    folders = []
    if args.all:
        for name in sorted(os.listdir(args.root)):
            candidate = os.path.join(args.root, name)
            if os.path.isdir(candidate) and os.path.exists(os.path.join(candidate, "scenario.json")):
                folders.append(candidate)
    elif args.folder:
        folders = [os.path.abspath(args.folder)]
    else:
        parser.error("give a scenario folder or --all")

    built = 0
    for folder in folders:
        target, error = build(folder, args.out)
        if error:
            print(f"{os.path.basename(folder)}: {error}")
            continue
        built += 1
        print(f"{target}  ({os.path.getsize(target):,} bytes)")
    print(f"packed: {built}")


if __name__ == "__main__":
    main()
