"""Automated test suite for NordLabAI.

    python tools/test_all.py            # all checks, summary, exit code
    python tools/test_all.py --verbose  # print every check's detail
    python tools/test_all.py --source   # clean checkout / CI: skip what only a build or
                                        # the developer machine has (plugins/, labels,
                                        # local scenarios) instead of failing on it

What it covers (no Archicad needed):
  1. build artifact: plugins/NordLabAI.apx and the shipped catalog files
  1b. engine: src/NordLabTapirEngine.cpp is generated from vendor/tapir, catalogue = engine
  2. JSON integrity of labels, recipes, unsafe_commands, index
  3. command labels: 832 entries, four languages, validator clean
  4. recipes: every command exists in the catalog
  5. scenarios: static validation (params, enums, {{paths}} vs output schemas)
  6. JavaScript syntax of the palette pages
  7. the node test suites (labels, journal, long tool results, scenario variables, unsafe list, MCP server)
  8. documentation: the knowledge file names the current features

Live checks that need a running Archicad live in tools/live_checks.py.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CATALOG = os.path.join(ROOT, "catalog")
PLUGIN_CATALOG = os.path.join(ROOT, "plugins", "catalog")
TOOLS = os.path.join(ROOT, "tools")
SCENARIO_ROOT = os.path.join(os.path.expanduser("~"), "OneDrive", "Документы", "NordLabAI", "scenarios")

NODE = os.environ.get("NODE") or shutil.which("node")

results = []
skipped = []
SOURCE_ONLY = False


def skip(name, why):
    skipped.append((name, why))
    if VERBOSE:
        print("SKIP " + name + " — " + why)


def check(name, ok, detail=""):
    results.append((name, bool(ok), detail))
    if not ok or VERBOSE:
        print(("PASS " if ok else "FAIL ") + name + ((" — " + detail) if detail and (not ok or VERBOSE) else ""))


def read_json(path):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def run_node(script, *args):
    if not NODE:
        return None, "node not found (set NODE)"
    proc = subprocess.run([NODE, script, *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    output = (proc.stdout or "").strip().splitlines()
    return proc.returncode, (output[-1] if output else (proc.stderr or "").strip()[:200])


def check_artifact():
    apx = os.path.join(ROOT, "plugins", "NordLabAI.apx")
    if SOURCE_ONLY and not os.path.exists(apx):
        skip("build artifact", "plugins/ is made by tools/build.ps1")
        return
    check("build: plugins/NordLabAI.apx exists", os.path.exists(apx))
    if os.path.exists(apx):
        size = os.path.getsize(apx)
        check("build: plugin size is sane", size > 900_000, f"{size:,} bytes")

    for name in ("index.json", "labels.json", "recipes.json", "unsafe_commands.json", "glossary.json",
                 "meta.json"):
        path = os.path.join(PLUGIN_CATALOG, name)
        check(f"catalog shipped: {name}", os.path.exists(path))
        if os.path.exists(path):
            try:
                with open(path, "rb") as handle:
                    raw = handle.read()
                check(f"catalog parses: {name}", not raw.startswith(b"\xef\xbb\xbf"), "file starts with a BOM")
                read_json(path)
                check(f"catalog parses: {name}", True)
            except ValueError as error:
                check(f"catalog parses: {name}", False, str(error))

    # The catalog is derived from Tapir's MIT-licensed commands.json: the notice
    # must travel with the data, and the licence files must ship next to the apx.
    meta_path = os.path.join(PLUGIN_CATALOG, "meta.json")
    if os.path.exists(meta_path):
        meta = read_json(meta_path)
        check("catalog: source and MIT notice", meta.get("license") == "MIT" and bool(meta.get("source")),
              f"license={meta.get('license')!r}")
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        check(f"licences: plugins/{name}", os.path.exists(os.path.join(ROOT, "plugins", name)))


def check_labels():
    path = os.path.join(CATALOG, "labels.json")
    if SOURCE_ONLY and not os.path.exists(path):
        skip("labels", "catalog/labels.json is made by tools/gen_command_labels.py (needs a model key)")
        return
    labels = read_json(path)
    index = read_json(os.path.join(CATALOG, "index.json"))
    entries = labels.get("labels") or {}
    check("labels: every command has one", len(entries) == len(index), f"{len(entries)} vs {len(index)}")

    sys.path.insert(0, ROOT)
    from tools import gen_command_labels as labels_tool

    problems = []
    for name, entry in entries.items():
        for problem in labels_tool.validate(name, entry):
            problems.append(f"{name}: {problem}")
    check("labels: validator clean", not problems, "; ".join(problems[:3]))
    check("labels: all four languages", all(
        all(str(entry.get(lang, "")).strip() for lang in labels_tool.LANGS) for entry in entries.values()))


def check_recipes():
    recipes = read_json(os.path.join(ROOT, "tools", "recipes.json"))
    commands = set()
    for name in os.listdir(os.path.join(CATALOG, "commands")):
        if name.endswith(".json"):
            commands.add(name[:-5])

    missing = []
    for recipe in recipes.get("recipes") or []:
        for step in recipe.get("steps") or []:
            command = step.get("command")
            if command and command not in commands:
                missing.append(f"{recipe.get('id')}: {command}")
    check("recipes: every step command exists", not missing, "; ".join(missing[:3]))
    check("recipes: at least five", len(recipes.get("recipes") or []) >= 5)


def check_engine():
    """The generated engine source is current and the catalogue lists exactly its commands."""
    proc = subprocess.run([sys.executable, os.path.join(TOOLS, "check_engine_catalog.py")],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    lines = (proc.stdout or proc.stderr or "").strip().splitlines()
    check("engine: catalogue = registered commands", proc.returncode == 0, " ".join(lines[-3:]))


def check_scenarios():
    sys.path.insert(0, TOOLS)
    import check_scenarios as scenarios_tool

    if not os.path.isdir(SCENARIO_ROOT):
        if SOURCE_ONLY:
            skip("scenarios", "no local scenario folder " + SCENARIO_ROOT)
            return
        check("scenarios: folder exists", False, SCENARIO_ROOT)
        return

    report = scenarios_tool.evaluate(SCENARIO_ROOT, os.path.join(CATALOG, "commands"))
    check("scenarios: at least one present", len(report) > 0, str(len(report)))
    broken = [item for item in report if item["problems"]]
    check("scenarios: no static problems", not broken,
          "; ".join(f"{item['id']}: {item['problems'][0]}" for item in broken[:3]))


def check_js_syntax():
    if not NODE:
        check("js: node available", False, "set NODE")
        return

    for page in ("app.html", "scenario.html", "commands.html", "help.html", "settings.html"):
        path = os.path.join(ROOT, "RFIX", page)
        with open(path, encoding="utf-8") as handle:
            html = handle.read()
        blocks = [block for block in __import__("re").findall(r"<script[^>]*>([\s\S]*?)</script>", html)]
        ok = True
        detail = ""
        for index, block in enumerate(blocks):
            with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False, encoding="utf-8") as handle:
                handle.write(block)
                temp = handle.name
            try:
                proc = subprocess.run([NODE, "--check", temp], capture_output=True, text=True, encoding="utf-8",
                                      errors="replace")
                if proc.returncode != 0:
                    ok = False
                    detail = (proc.stderr or "").strip().splitlines()[-1][:160]
                    break
            finally:
                os.unlink(temp)
        check(f"js: {page} blocks parse", ok, detail)


def check_node_suites():
    for script, label in (
        ("tools/check_scenario_vars.js", "scenario variables"),
        ("tools/check_journal.js", "journal"),
        ("tools/check_command_labels.js", "command labels"),
        ("tools/check_tool_result.js", "long tool results"),
        ("tools/check_unsafe.js", "unsafe list"),
        ("mcp/test/test.js", "MCP server"),
    ):
        path = os.path.join(ROOT, script)
        if not os.path.exists(path):
            check(f"node: {label}", False, "script missing")
            continue
        code, detail = run_node(path)
        check(f"node: {label}", code == 0, detail or "")


def check_docs():
    path = os.path.join(ROOT, "docs", "knowledge.md")
    with open(path, encoding="utf-8") as handle:
        text = handle.read()
    for marker in ("Журнал прогонов", "Рецепты", "Вложения в диалог", "Инструкции рабочей области",
                   "Сценарии: переменные", "outputSchema"):
        check(f"docs: {marker}", marker in text)


def main():
    global VERBOSE, SOURCE_ONLY
    parser = argparse.ArgumentParser()
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--source", action="store_true")
    args = parser.parse_args()
    VERBOSE = args.verbose
    SOURCE_ONLY = args.source

    check_artifact()
    check_engine()
    check_labels()
    check_recipes()
    check_scenarios()
    check_js_syntax()
    check_node_suites()
    check_docs()

    failed = [name for name, ok, _ in results if not ok]
    print()
    print(f"{len(results) - len(failed)}/{len(results)} checks passed"
          + (f", {len(skipped)} groups skipped (--source)" if skipped else ""))
    if failed:
        print("failed:")
        for name in failed:
            print("  -", name)
    sys.exit(1 if failed else 0)


VERBOSE = False

if __name__ == "__main__":
    main()
