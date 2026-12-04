"""Check that the catalogue describes exactly the embedded engine.

    python tools/check_engine_catalog.py

- src/NordLabTapirEngine.cpp is what tools/gen_tapir_engine.py makes of vendor/tapir;
- catalog/ is for the same Tapir tag as vendor/tapir (vendor/tapir/README.md marker);
- the catalogue lists the same commands as the engine registers, no more, no fewer.

A command the catalogue lists but the engine lacks would be offered to the model and
fail in Archicad; one the engine has but the catalogue lacks is invisible.
"""

import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    gen = os.path.join(ROOT, "tools", "gen_tapir_engine.py")
    problems = []

    check = subprocess.run([sys.executable, gen, "--check"], capture_output=True, text=True)
    if check.returncode != 0:
        problems.append((check.stdout + check.stderr).strip())

    listed = subprocess.run([sys.executable, gen, "--list"], capture_output=True, text=True, check=True)
    engine = set(listed.stdout.split())

    readme = open(os.path.join(ROOT, "vendor", "tapir", "README.md"), encoding="utf-8").read()
    m = re.search(r"<!-- tapir: (\S+)", readme)
    vendor_tag = m.group(1) if m else None

    catalog = os.path.join(ROOT, "catalog")
    try:
        meta = json.load(open(os.path.join(catalog, "meta.json"), encoding="utf-8"))
        index = json.load(open(os.path.join(catalog, "index.json"), encoding="utf-8"))
    except OSError:
        print("catalog/ is missing: python tools/fetch_catalog.py --tag %s" % (vendor_tag or "<tag>"))
        return 1
    names = {e["n"] for e in index}

    if meta.get("tapirTag") != vendor_tag:
        problems.append("catalog/ is Tapir %s, vendor/tapir is %s: python tools/fetch_catalog.py --tag %s"
                        % (meta.get("tapirTag"), vendor_tag, vendor_tag))
    only_catalog = sorted(names - engine)
    only_engine = sorted(engine - names)
    if only_catalog:
        problems.append("in the catalogue, not registered by the engine: %s" % ", ".join(only_catalog[:20]))
    if only_engine:
        problems.append("registered by the engine, not in the catalogue: %s" % ", ".join(only_engine[:20]))
    missing_files = sorted(n for n in names if not os.path.exists(os.path.join(catalog, "commands", n + ".json")))
    if missing_files:
        problems.append("index.json names commands without a file: %s" % ", ".join(missing_files[:20]))

    if problems:
        print("engine/catalogue mismatch:")
        for p in problems:
            print("  -", p)
        return 1
    print("engine and catalogue match: Tapir %s, %d commands" % (vendor_tag, len(engine)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
