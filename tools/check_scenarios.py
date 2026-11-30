"""Static check of scenario packages against the shipped Tapir catalog.

    python tools/check_scenarios.py [--root <scenarios folder>] [--json]

For every scenario it verifies:
  * the step op is one the engine knows
  * every call names a command that exists in catalog/commands
  * parameter keys / required fields / enum literals match the input schema
  * every {{path}} resolves through the outputSchema of the step that produced it

Used by tools/test_all.py; prints a readable report on its own.
"""

import argparse
import glob
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_ROOT = os.path.join(os.path.expanduser("~"), "OneDrive", "Документы", "NordLabAI", "scenarios")
COMMANDS = os.path.join(ROOT, "catalog", "commands")


def load_command(name, commands_dir=COMMANDS):
    path = os.path.join(commands_dir, name + ".json")
    if not os.path.exists(path):
        return None
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def tokens(path):
    parts = []
    for chunk in str(path).split("."):
        name, _, indexes = chunk.partition("[")
        if name:
            parts.append(name)
        if indexes:
            for piece in indexes.rstrip("]").split("]["):
                if piece.isdigit():
                    parts.append(int(piece))
    return parts


def collect_placeholders(value, out):
    if isinstance(value, str):
        index = 0
        while True:
            start = value.find("{{", index)
            if start < 0:
                break
            end = value.find("}}", start)
            if end < 0:
                break
            out.append(value[start + 2:end].strip())
            index = end + 2
    elif isinstance(value, list):
        for item in value:
            collect_placeholders(item, out)
    elif isinstance(value, dict):
        for item in value.values():
            collect_placeholders(item, out)
    return out


def check_path(path, schemas):
    parts = tokens(path)
    root = parts.pop(0)
    if root not in schemas:
        return "unknown variable {{{}}} — known: {}".format(path, ", ".join(sorted(schemas)))
    schema = schemas[root]
    at = root
    for part in parts:
        if schema is None:
            return None
        if isinstance(part, int):
            if schema.get("type") != "array" or not schema.get("items"):
                return "{{{}}} — {} is not an array".format(path, at)
            schema = schema["items"]
            at += "[%d]" % part
            continue
        props = schema.get("properties") or {}
        if part not in props:
            return "{{{}}} — no field '{}' in {}; available: {}".format(
                path, part, at, ", ".join(props) or "—")
        schema = props[part]
        at += "." + part
    return None


def type_ok(value, schema):
    want = schema.get("type")
    if not want:
        return True
    if want == "array":
        return isinstance(value, list)
    if want == "object":
        return isinstance(value, dict)
    if want == "string":
        return isinstance(value, str)
    if want == "boolean":
        return isinstance(value, bool)
    if want in ("number", "integer"):
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    return True


def check_params(command, params, schemas, commands_dir=COMMANDS):
    problems = []
    entry = load_command(command, commands_dir)
    if entry is None:
        return ["command not found in the catalog"]

    schema = entry.get("inputSchema") or {}
    props = schema.get("properties") or {}
    if schema.get("additionalProperties") is False:
        extra = [key for key in params if key not in props]
        if extra:
            problems.append("unknown parameter(s): {} — allowed: {}".format(
                ", ".join(extra), ", ".join(props)))
    missing = [key for key in (schema.get("required") or []) if key not in params]
    if missing:
        problems.append("missing required: " + ", ".join(missing))

    for key, value in params.items():
        prop = props.get(key)
        if not prop:
            continue
        placeholders = collect_placeholders(value, [])
        enums = prop.get("enum")
        if enums and not placeholders and value not in enums:
            problems.append('"{}": {} not in {}'.format(key, json.dumps(value, ensure_ascii=False),
                                                        ", ".join(map(str, enums[:8]))))
        item_enum = (prop.get("items") or {}).get("enum")
        if item_enum and isinstance(value, list):
            bad = [item for item in value if item not in item_enum]
            if bad:
                problems.append('"{}": {} not in {}'.format(key, json.dumps(bad, ensure_ascii=False),
                                                           ", ".join(map(str, item_enum[:8]))))
        if not placeholders and not type_ok(value, prop):
            problems.append('"{}": expected {}, got {}'.format(key, prop.get("type"), type(value).__name__))

    for path in set(collect_placeholders(params, [])):
        problem = check_path(path, schemas)
        if problem:
            problems.append(problem)

    return problems


def inspect(path, commands_dir=COMMANDS):
    with open(path, encoding="utf-8") as handle:
        scenario = json.load(handle)

    schemas = {}
    for param in scenario.get("params") or []:
        if param.get("key"):
            schemas[param["key"]] = None

    lines = []
    problems = []
    for index, step in enumerate(scenario.get("steps") or [], 1):
        op = step.get("op")
        command = step.get("command") or ""
        label = "{} {}".format(index, op)
        if op == "call":
            entry = load_command(command, commands_dir)
            label += " " + command
            problems.extend("шаг {}: {}".format(index, problem)
                            for problem in check_params(command, step.get("params") or {}, schemas, commands_dir))
            if step.get("as"):
                schemas[step["as"]] = (entry or {}).get("outputSchema")
                label += ' as "{}"'.format(step["as"])
        elif op in ("ai.extractTable", "csv.write", "resolve"):
            if step.get("as"):
                schemas[step["as"]] = {"type": "array"} if op == "ai.extractTable" else None
        else:
            problems.append("шаг {}: неизвестный op {}".format(index, op))
        lines.append(label)

    return scenario, lines, problems


def evaluate(root=DEFAULT_ROOT, commands_dir=COMMANDS, pattern=None):
    paths = sorted(glob.glob(os.path.join(root, pattern or "*", "scenario.json")),
                   key=os.path.getmtime, reverse=True)
    report = []
    for path in paths:
        scenario, lines, problems = inspect(path, commands_dir)
        folder = os.path.dirname(path)
        report.append({
            "id": scenario.get("id") or os.path.basename(folder),
            "title": scenario.get("title", ""),
            "effects": scenario.get("effects", ""),
            "status": scenario.get("status", ""),
            "params": len(scenario.get("params") or []),
            "steps": lines,
            "ui": os.path.exists(os.path.join(folder, "ui.html")),
            "problems": problems,
        })
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=DEFAULT_ROOT)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()

    report = evaluate(args.root)
    if args.json:
        json.dump(report, sys.stdout, ensure_ascii=False, indent=1)
        return

    print("scenarios:", len(report))
    for item in report:
        print()
        print("=" * 78)
        print(item["id"], "|", item["title"], "| effects:", item["effects"], "| status:", item["status"],
              "| params:", item["params"], "| custom UI:", "да" if item["ui"] else "нет")
        for step in item["steps"]:
            print("   step", step)
        if item["problems"]:
            print("   PROBLEMS:")
            for problem in item["problems"]:
                print("     -", problem)
        else:
            print("   ok: параметры и переменные сходятся со схемами")


if __name__ == "__main__":
    main()
