"""Live checks against a running Archicad through Tapir (port 19723).

    python tools/live_checks.py [--project <substring>]

They exercise the data path the scenarios use, not the GUI: counts, the
"windows by height" query for two stories, property values, selection.
Everything here is read-only except the last selection check, which selects the
windows the scenario would select (Ctrl+Z is not needed for a selection).
"""

import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import tapir_client as tapir

PROPERTY_GROUP = "Окно/Дверь"
HEIGHT_PROPERTY = "Высота Проема О/Д (Archicad 20)"


def value_of(property_value):
    value = property_value.get("propertyValue")
    return value.get("value", value) if isinstance(value, dict) else value


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", default="")
    parser.add_argument("--select", action="store_true", help="also run the selection step")
    args = parser.parse_args()

    failures = 0

    def check(name, ok, detail=""):
        nonlocal failures
        if not ok:
            failures += 1
        print(("PASS " if ok else "FAIL ") + name + ((" — " + detail) if detail else ""))

    try:
        version = tapir.run("GetAddOnVersion")
        check("tapir: add-on answers", bool(version), json.dumps(version, ensure_ascii=False)[:80])
    except Exception as error:                                   # noqa: BLE001
        print("FAIL tapir: no answer —", error)
        return 1

    project = tapir.run("GetProjectInfo")
    name = project.get("projectName", "")
    check("project: open", bool(name), name)
    if args.project:
        check("project: expected one", args.project.lower() in name.lower(), name)

    counts = {}
    for types in (["Window"], ["Wall"], ["Object"], ["Dimension"]):
        counts[types[0]] = tapir.run("GetElementsByCriteria", {"types": types, "countOnly": True}).get("count")
    check("model: windows found", (counts.get("Window") or 0) > 0, str(counts))
    print("     counts:", json.dumps(counts, ensure_ascii=False))

    criteria = {
        "types": ["Window"],
        "filters": ["IsVisibleByLayer"],
        "propertyCriteria": [
            {"propertyGroupName": PROPERTY_GROUP, "propertyName": HEIGHT_PROPERTY,
             "operator": "greaterOrEqual", "value": "0.6"},
            {"propertyGroupName": PROPERTY_GROUP, "propertyName": HEIGHT_PROPERTY,
             "operator": "lessOrEqual", "value": "10"},
        ],
        "limit": 500,
    }

    windows = {}
    started = time.time()
    for floor in (0, 7):
        found = tapir.run("GetElementsByCriteria", dict(criteria, floorIndices=[floor]))
        windows[floor] = found.get("elements") or []
        check(f"query: windows on floor {floor}", found.get("count") == len(windows[floor]),
              f"{found.get('count')} in {time.time() - started:.2f}s")

    found_0 = windows.get(0) or []
    if not found_0:
        print("      no windows on floor 0 — property table not checked")
        return 1 if failures else 0

    property_ids = []
    for query, group in (("ElementID", "GeneralElemProperties"),
                         ("Ширина Проема", PROPERTY_GROUP),
                         ("Высота Проема", PROPERTY_GROUP),
                         ("Высота Подоконника", "Расположение")):
        params = {"query": query, "limit": 3}
        if group:
            params["propertyGroup"] = group
        props = tapir.run("SearchProperties", params).get("properties") or []
        if props:
            property_ids.append(props[0]["propertyId"]["guid"])
    check("properties: four ids resolved", len(property_ids) == 4, str(len(property_ids)))

    started = time.time()
    values = tapir.run("GetPropertyValuesOfElements", {
        "elements": found_0,
        "properties": [{"propertyId": {"guid": guid}} for guid in property_ids],
        "includeAvailability": True,
        "useSIUnits": True,
    })
    size = len(json.dumps(values, ensure_ascii=False))
    rows = values.get("propertyValuesForElements") or []
    check("values: one row per window", len(rows) == len(found_0), f"{len(rows)} rows, {size:,} bytes")
    check("values: under the 2 MB event cap", size < 2_000_000, f"{size:,} bytes")
    print(f"     property values for {len(found_0)} windows in {time.time() - started:.2f}s")

    if rows:
        cells = [value_of(pv) for pv in (rows[0].get("propertyValues") or [])]
        print("     first row:", json.dumps(cells, ensure_ascii=False)[:160])

    payload = tapir.run("GetPropertyValuesOfElements", {
        "elements": (tapir.run("GetElementsByCriteria", {"types": ["Object"], "limit": 500}).get("elements") or []),
        "properties": [{"propertyId": {"guid": guid}} for guid in property_ids],
        "includeAvailability": True,
        "useSIUnits": True,
    })
    heavy = len(json.dumps(payload, ensure_ascii=False))
    check("values: 500 objects under the cap", heavy < 2_000_000, f"{heavy:,} bytes")

    if args.select:
        tapir.run("ChangeSelectionOfElements", {"addElementsToSelection": found_0})
        selected = tapir.run("GetSelectedElements").get("elements") or []
        check("selection: floor 0 windows selected", len(selected) == len(found_0),
              f"{len(selected)} of {len(found_0)}")

    print()
    print("live checks:", "all passed" if failures == 0 else f"{failures} failed")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
