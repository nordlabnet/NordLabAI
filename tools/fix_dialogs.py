"""Repair interrupted tool turns in saved NordLabAI dialogs.

A turn that stops between an assistant message with tool_calls and the tool
answers leaves a dangling call in the history; every following request then
fails with HTTP 400 "an assistant message with 'tool_calls' must be followed by
tool messages". The palette repairs such a history on the fly, and this script
repairs the files on disk too.

    python tools/fix_dialogs.py            # report only
    python tools/fix_dialogs.py --apply    # write a .bak and repair in place
"""

import argparse
import glob
import io
import json
import os
import time

DIALOGS = os.path.join(os.path.expanduser("~"), "Documents", "NordLabAI Workspaces", "*", ".nordlab", "dialogs",
                       "*.jsonl")

INTERRUPTED = json.dumps({"nordlabError": "the call was interrupted; no result"}, ensure_ascii=False)


def dangling_calls(rows):
    """(assistant row index, [call ids without a tool answer])."""
    found = []
    for index, row in enumerate(rows):
        if row.get("role") != "assistant" or not row.get("tool_calls"):
            continue
        answered = set()
        cursor = index + 1
        while cursor < len(rows) and rows[cursor].get("role") == "tool":
            answered.add(rows[cursor].get("tool_call_id"))
            cursor += 1
        missing = [call.get("id") for call in row["tool_calls"] if call.get("id") and call.get("id") not in answered]
        if missing:
            found.append((index, missing))
    return found


def repair(rows):
    out = []
    index = 0
    while index < len(rows):
        row = rows[index]
        out.append(row)
        if row.get("role") == "assistant" and row.get("tool_calls"):
            answered = set()
            cursor = index + 1
            while cursor < len(rows) and rows[cursor].get("role") == "tool":
                answered.add(rows[cursor].get("tool_call_id"))
                out.append(rows[cursor])
                cursor += 1
            stamp = row.get("ts") or time.strftime("%Y-%m-%dT%H:%M:%S")
            for call in row["tool_calls"]:
                if call.get("id") and call.get("id") not in answered:
                    out.append({"role": "tool", "tool_call_id": call["id"], "content": INTERRUPTED,
                                "ts": stamp, "type": "message"})
            index = cursor
            continue
        index += 1
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()

    paths = sorted(glob.glob(DIALOGS), key=os.path.getmtime, reverse=True)
    if not paths:
        print("no dialogs found")
        return

    total = 0
    for path in paths:
        with io.open(path, encoding="utf-8") as handle:
            rows = [json.loads(line) for line in handle if line.strip()]
        found = dangling_calls(rows)
        if not found:
            continue

        calls = sum(len(items) for _, items in found)
        total += calls
        print(f"{os.path.basename(path)}: {calls} unanswered call(s) in {len(found)} turn(s)")
        for index, missing in found[:3]:
            print("   at row", index, "->", ", ".join(missing)[:120])

        if args.apply:
            backup = path + ".bak-" + time.strftime("%Y%m%d-%H%M%S")
            with io.open(backup, "w", encoding="utf-8") as handle:
                for row in rows:
                    handle.write(json.dumps(row, ensure_ascii=False) + "\n")
            with io.open(path, "w", encoding="utf-8", newline="\n") as handle:
                for row in repair(rows):
                    handle.write(json.dumps(row, ensure_ascii=False) + "\n")
            print("   repaired; backup:", os.path.basename(backup))

    if total == 0:
        print("all dialogs are clean")
    elif not args.apply:
        print("run with --apply to write the repair")


if __name__ == "__main__":
    main()
