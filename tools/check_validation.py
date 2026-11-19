"""Reproduce the reported Tapir error and check the new schema validation logic."""

import json
import os

CATALOG = os.path.join("catalog", "commands")


def command_schema(name):
    path = os.path.join(CATALOG, name + ".json")
    if not os.path.exists(path):
        return None
    return json.load(open(path, encoding="utf-8"))


def validate(command, params):
    entry = command_schema(command)
    if not entry or not entry.get("inputSchema"):
        return None
    schema = entry["inputSchema"]
    p = params if isinstance(params, dict) else {}

    if schema.get("additionalProperties") is False and schema.get("properties"):
        allowed = list(schema["properties"])
        extra = [k for k in p if k not in allowed]
        if extra:
            return "unknown parameter(s): %s. Allowed: %s" % (", ".join(extra), ", ".join(allowed))

    missing = [k for k in schema.get("required", []) if k not in p]
    if missing:
        return "missing required parameter(s): " + ", ".join(missing)

    for key, val in p.items():
        prop = (schema.get("properties") or {}).get(key)
        if not prop:
            continue
        variants = [prop] + (prop.get("anyOf") or []) + (prop.get("oneOf") or [])
        enums = [v["enum"] for v in variants if isinstance(v, dict) and "enum" in v]
        if enums and not any(val in e for e in enums):
            return 'invalid value for "%s": %s. Allowed: %s' % (key, json.dumps(val), ", ".join(enums[0][:12]))
    return None


cases = [
    ("GetElementsByType", {"types": ["Wall"]}),          # the reported failure
    ("GetElementsByType", {"elementType": "Wall"}),      # correct
    ("GetElementsByType", {"elementType": "Brick"}),     # bad enum
    ("DeleteElements", {}),                              # missing required
    ("GetSelectedElements", {}),                         # no params needed
]

for cmd, params in cases:
    print("%-20s %-28s -> %s" % (cmd, json.dumps(params), validate(cmd, params) or "OK"))
