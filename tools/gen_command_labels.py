"""Generate catalog/labels.json — human labels for every Tapir command.

    python tools/gen_command_labels.py                # all commands, resumable
    python tools/gen_command_labels.py --limit 20     # smoke run on the first 20
    python tools/gen_command_labels.py --force        # ignore the cache
    python tools/gen_command_labels.py --check        # coverage check only, exit 1 if short
    python tools/gen_command_labels.py --review-only  # rebuild labels.review.tsv

What it does
------------
The palette shows a raw Tapir name in the approval card ("CreateAssociativeDimensions"),
which says nothing to a designer. Every command of catalog/index.json gets a short
imperative label in EN/RU/ES/DE, plus a risk class computed from the name (no model
involved) and the translated group name.

Inputs : catalog/index.json, catalog/glossary.json
Outputs: catalog/labels.json          labels + risk + groups, read by NordLab.catalogLabels()
         catalog/labels.review.tsv    one row per command, for a human read-through
Cache  : catalog/.labels-cache.json   key = command name + description hash, so a rerun
                                      only asks the model for what is missing
Key    : DEEPSEEK_API_KEY from the environment, else from %USERPROFILE%\\.dsh\\.env
"""

import argparse
import hashlib
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

LANGS = ("en", "ru", "es", "de")
ENDPOINT = "https://api.deepseek.com/chat/completions"
MODEL = "deepseek-chat"
BATCH = 20
DESC_LIMIT = 420

# Latin words that may legitimately stay in a Russian/Spanish/German label.
ALLOWED_LATIN = (
    "3D", "2D", "BIM", "IFC", "MEP", "GDL", "BCF", "GUID", "JSON", "API",
    "DXF", "DWG", "PDF", "ID", "AC", "HVAC", "UV", "XL",
    "ARCHICAD", "GSID", "BIMCLOUD", "ACTION", "CENTER",
)

DELETE_RE = re.compile(r"^(Delete|Remove|Purge|Clear)")
READ_RE = re.compile(r"^(Get|Find|Search|Resolve|Calculate|Evaluate|Is|Has|Count|Enumerate|Filter|List)")
INTERACTIVE_RE = re.compile(r"(FromUser|^Pick|^Show|^Print|^Publish|^Quit|^Open|^New|^Save|^Import|^Export)")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CATALOG = os.path.join(ROOT, "catalog")
# The cache stays out of catalog/: build.ps1 copies that folder to the plugin
# verbatim, and a build artifact must not ship with the palette.
CACHE = os.path.join(ROOT, "tools", ".labels-cache.json")


# --------------------------------------------------------------------------- io


def read_json(path, default=None):
    try:
        with open(path, encoding="utf-8") as fh:
            return json.load(fh)
    except (OSError, ValueError):
        return default


def write_json(path, data, indent=None):
    with open(path, "w", encoding="utf-8") as fh:
        if indent is None:
            json.dump(data, fh, ensure_ascii=False, separators=(",", ":"))
        else:
            json.dump(data, fh, ensure_ascii=False, indent=indent)


def api_key():
    key = os.environ.get("DEEPSEEK_API_KEY", "").strip()
    if key:
        return key
    env = os.path.join(os.path.expanduser("~"), ".dsh", ".env")
    try:
        with open(env, encoding="utf-8") as fh:
            for line in fh:
                if line.startswith("DEEPSEEK_API_KEY="):
                    return line.split("=", 1)[1].strip().strip('"').strip("'")
    except OSError:
        pass
    return ""


# ---------------------------------------------------------------------- model io


def chat(messages, key, retries=3):
    body = json.dumps({
        "model": MODEL,
        "messages": messages,
        "temperature": 0,
        "max_tokens": 4000,
        "response_format": {"type": "json_object"},
    }).encode("utf-8")
    last = ""
    for attempt in range(retries):
        req = urllib.request.Request(
            ENDPOINT, data=body,
            headers={"Content-Type": "application/json", "Authorization": "Bearer " + key},
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=180) as resp:
                data = json.load(resp)
            return data["choices"][0]["message"]["content"]
        except urllib.error.HTTPError as exc:
            last = "HTTP %s: %s" % (exc.code, exc.read().decode("utf-8", "replace")[:200])
        except Exception as exc:  # noqa: BLE001 - transport errors are retried alike
            last = "%s: %s" % (type(exc).__name__, exc)
        time.sleep(2 + 3 * attempt)
    raise RuntimeError("model call failed: " + last)


def term_sheet(glossary):
    """One line per glossary term: en -> ru / es / de (first form only)."""
    lines = []
    for term in glossary.get("terms") or []:
        en = (term.get("en") or "").strip()
        if not en:
            continue
        cells = [en, (term.get("ru") or [""])[0], (term.get("es") or [""])[0], (term.get("de") or [""])[0]]
        lines.append(" | ".join(cells))
    return "\n".join(lines)


SYSTEM = """You localize the command catalog of an Archicad automation palette.

For every Tapir API command you get its English description. Return a short label of
what the command does for a designer's UI, in four languages: en, ru, es, de.

Rules:
- An imperative phrase naming the user-visible action: "Create associative dimensions",
  "Удалить элементы", "Задать параметры элементов".
- 2 to 5 words, no trailing period, no quotes, no parentheses unless unavoidable.
- Use ONLY the TERMS dictionary below for domain objects (wall, slab, dimension, pen...).
  Take the first translation listed for a term.
- Do not translate the API name word by word: name the action a designer would name.
  "SetDetailsOfElements" is "Задать параметры элементов", not "Задать детали элементов".
- No product names (Tapir, Archicad API, JSON) in the label.
- Russian: perfective imperative, informal, no "Вы".
- Spanish and German: the form Archicad menus use, consistent across the whole list.
- The same action on different tools keeps the same verb ("Создать стены", "Создать плиты").

Answer with JSON only, no prose:
{"labels":{"<CommandName>":{"en":"...","ru":"...","es":"...","de":"..."}}}"""

GROUPS_SYSTEM = """You translate the group names of an Archicad automation command catalog.

Return each group name in English, Russian, Spanish and German, as a short noun phrase
in the plural used in menus ("Element Commands" -> "Команды элементов", "Elementos").

Answer with JSON only: {"groups":{"<English group>":{"en":"...","ru":"...","es":"...","de":"..."}}}"""


# ---------------------------------------------------------------------- helpers


def risk_of(name):
    if DELETE_RE.match(name):
        return "delete"
    if INTERACTIVE_RE.search(name):
        return "interactive"
    if READ_RE.match(name):
        return "read"
    return "write"


def latin_problems(label, lang):
    """Russian labels must not keep Latin words (except the allowed abbreviations)."""
    if lang != "ru":
        return None
    rest = label
    for word in ALLOWED_LATIN:
        rest = re.sub(r"\b%s\b" % re.escape(word), " ", rest, flags=re.IGNORECASE)
    found = re.findall(r"[A-Za-z]{2,}", rest)
    if found:
        return "%s label has Latin words: %s" % (lang, ", ".join(sorted(set(found))))
    return None


BAD_LABEL = re.compile(r"(Tapir|Archicad API|\bJSON\b)")


def validate(name, item):
    """Problems of one label object, as strings; empty list means acceptable."""
    problems = []
    if not isinstance(item, dict):
        return ["not an object"]
    for lang in LANGS:
        label = item.get(lang)
        if not isinstance(label, str) or not label.strip():
            problems.append("%s label is empty" % lang)
            continue
        label = label.strip()
        if len(label) > 64:
            problems.append("%s label is too long (%d)" % (lang, len(label)))
        if "\n" in label:
            problems.append("%s label has a line break" % lang)
        if BAD_LABEL.search(label):
            problems.append("%s label leaks implementation words: %s" % (lang, label))
        if label.lower() == name.lower():
            problems.append("%s label is the raw API name" % lang)
        latin = latin_problems(label, lang)
        if latin:
            problems.append(latin)
    return problems


def label_key(name, description):
    return hashlib.sha1((name + "\x00" + (description or "")).encode("utf-8")).hexdigest()[:16]


# ------------------------------------------------------------------------ steps


def translate_groups(groups, key):
    listing = "\n".join("- " + g for g in groups)
    content = chat([
        {"role": "system", "content": GROUPS_SYSTEM},
        {"role": "user", "content": "Group names:\n" + listing},
    ], key)
    parsed = json.loads(content)
    out = {}
    for group in groups:
        item = (parsed.get("groups") or {}).get(group) or {}
        out[group] = {lang: (item.get(lang) or group).strip() for lang in LANGS}
    return out


def translate_batch(batch, glossary, key):
    terms = term_sheet(glossary)
    lines = []
    for cmd in batch:
        desc = (cmd.get("d") or "").replace("\n", " ").strip()[:DESC_LIMIT]
        lines.append("%s | %s | %s" % (cmd["n"], cmd.get("g", ""), desc))
    content = chat([
        {"role": "system", "content": SYSTEM},
        {"role": "user", "content": "TERMS (en | ru | es | de):\n" + terms +
                                    "\n\nCOMMANDS (name | group | description):\n" + "\n".join(lines)},
    ], key)
    return (json.loads(content).get("labels") or {})


def ensure_labels(limit=None, force=False, only=None, quiet=False):
    index = read_json(os.path.join(CATALOG, "index.json"), []) or []
    glossary = read_json(os.path.join(CATALOG, "glossary.json"), {}) or {}
    cache_path = CACHE
    cache = read_json(cache_path, {}) or {}
    legacy = os.path.join(CATALOG, ".labels-cache.json")
    if not cache and os.path.exists(legacy):
        cache = read_json(legacy, {}) or {}
        if cache:
            write_json(cache_path, cache)
            os.remove(legacy)

    key = api_key()
    if not key:
        sys.exit("DEEPSEEK_API_KEY is not set (environment or ~/.dsh/.env)")

    only = set(only or [])
    todo = []
    for cmd in index:
        k = label_key(cmd["n"], cmd.get("d"))
        if only:
            if cmd["n"] in only:
                todo.append(cmd)
            continue
        if not force and (cache.get(cmd["n"]) or {}).get("key") == k:
            continue
        todo.append(cmd)
    pending = len(todo)
    if limit:
        todo = todo[:limit]

    if not quiet:
        print("commands: %d, cached: %d, to translate: %d" % (len(index), len(index) - pending, len(todo)))

    failures = []
    for start in range(0, len(todo), BATCH):
        chunk = todo[start:start + BATCH]
        try:
            got = translate_batch(chunk, glossary, key)
        except Exception as exc:  # noqa: BLE001 - keep going, report at the end
            failures.append("batch %d: %s" % (start // BATCH + 1, exc))
            continue

        for cmd in chunk:
            name = cmd["n"]
            item = got.get(name)
            problems = validate(name, item) if item else ["missing from the model answer"]
            if item:
                item = {lang: str(item.get(lang, "")).strip() for lang in LANGS}
            cache[name] = {"key": label_key(name, cmd.get("d")), "label": item or {}, "problems": problems}
            if problems and not quiet:
                print("  ! %s: %s" % (name, "; ".join(problems)))
        write_json(cache_path, cache)
        if not quiet:
            print("  batch %d/%d done (%d commands)" % (start // BATCH + 1,
                                                        (len(todo) + BATCH - 1) // BATCH,
                                                        min(start + BATCH, len(todo))))

    missing = [c["n"] for c in index if not (cache.get(c["n"]) or {}).get("label", {}).get("ru")]
    if failures:
        print("failed batches: %s" % "; ".join(failures))
    print("translated: %d/%d, still missing: %d" % (len(index) - len(missing), len(index), len(missing)))
    return index, cache


def load_override():
    """Curated fixes, tracked in the repo (catalog/ itself is git-ignored)."""
    for path in (os.path.join(ROOT, "tools", "labels.override.json"),
                 os.path.join(CATALOG, "labels.override.json")):
        if not os.path.exists(path):
            continue
        data = read_json(path, None)
        if data is None:
            sys.exit("cannot parse the override file: " + path)
        return data.get("labels") or {}
    return {}


def build_labels(index, cache):
    override = load_override()
    labels = {}
    for cmd in index:
        name = cmd["n"]
        entry = (cache.get(name) or {}).get("label") or {}
        merged = dict(entry)
        if name in override:
            merged.update({k: v for k, v in override[name].items() if k in LANGS})
        labels[name] = {
            "group": cmd.get("g") or "",
            "risk": risk_of(name),
            **{lang: (merged.get(lang) or name) for lang in LANGS},
        }

    groups = sorted({c.get("g") for c in index if c.get("g")})
    group_labels = (read_json(os.path.join(CATALOG, "labels.groups.json"), {}) or {}).get("groups") or {}
    doc = {
        "version": 1,
        "generated": time.strftime("%Y-%m-%d"),
        "model": MODEL,
        "commandCount": len(labels),
        "groups": {g: group_labels.get(g, {lang: g for lang in LANGS}) for g in groups},
        "labels": labels,
    }
    write_json(os.path.join(CATALOG, "labels.json"), doc)
    write_review(index, labels)
    return doc


def write_review(index, labels):
    path = os.path.join(CATALOG, "labels.review.tsv")
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("command\tgroup\trisk\ten\tru\tes\tde\tdescription\n")
        for cmd in sorted(index, key=lambda c: (c.get("g") or "", c["n"])):
            label = labels.get(cmd["n"], {})
            desc = (cmd.get("d") or "").replace("\n", " ").replace("\t", " ").strip()[:160]
            fh.write("\t".join([cmd["n"], cmd.get("g") or "", label.get("risk", ""),
                                label.get("en", ""), label.get("ru", ""),
                                label.get("es", ""), label.get("de", ""), desc]) + "\n")


def check():
    index = read_json(os.path.join(CATALOG, "index.json"), []) or []
    labels = (read_json(os.path.join(CATALOG, "labels.json"), {}) or {}).get("labels") or {}
    missing = [c["n"] for c in index if c["n"] not in labels]
    broken = [n for n, item in labels.items() if any(not str(item.get(lang, "")).strip() for lang in LANGS)]
    print("commands: %d, labels: %d, missing: %d, broken: %d" % (len(index), len(labels), len(missing), len(broken)))
    for name in missing[:10]:
        print("  missing:", name)
    for name in broken[:10]:
        print("  broken:", name)
    return 0 if not missing and not broken else 1


def main():
    ap = argparse.ArgumentParser(description="Generate catalog/labels.json for the palette UI.")
    ap.add_argument("--limit", type=int, default=None, help="translate only the first N commands")
    ap.add_argument("--force", action="store_true", help="ignore the cache and redo everything")
    ap.add_argument("--only", default=None, help="comma separated command names to translate again")
    ap.add_argument("--check", action="store_true", help="verify coverage only")
    ap.add_argument("--review-only", action="store_true", help="rebuild labels.review.tsv from labels.json")
    args = ap.parse_args()

    if args.check:
        sys.exit(check())

    index = read_json(os.path.join(CATALOG, "index.json"), []) or []
    if args.review_only:
        labels = (read_json(os.path.join(CATALOG, "labels.json"), {}) or {}).get("labels") or {}
        write_review(index, labels)
        print("review written:", os.path.join(CATALOG, "labels.review.tsv"))
        return

    index, cache = ensure_labels(limit=args.limit, force=args.force,
                                 only=[n.strip() for n in (args.only or "").split(",") if n.strip()])

    if not os.path.exists(os.path.join(CATALOG, "labels.groups.json")):
        key = api_key()
        if key:
            groups = sorted({c.get("g") for c in index if c.get("g")})
            write_json(os.path.join(CATALOG, "labels.groups.json"), {"groups": translate_groups(groups, key)}, indent=1)
            print("groups translated:", len(groups))

    doc = build_labels(index, cache)
    print("labels.json written: %d commands, %d bytes" % (doc["commandCount"],
                                                          os.path.getsize(os.path.join(CATALOG, "labels.json"))))


if __name__ == "__main__":
    main()
