"""Check the Brave Search key and the exact endpoint the add-on calls.

The key is read from the BRAVE_KEY environment variable so it never lands in git:

    $env:BRAVE_KEY = "BSA..."   ; python tools/check_brave.py
"""

import json
import os
import sys
import urllib.parse
import urllib.request

KEY = os.environ.get("BRAVE_KEY", "").strip()
if not KEY:
    sys.exit("set BRAVE_KEY first, e.g.  $env:BRAVE_KEY = \"BSA...\"")

QUERY = "Archicad API dimension associative"

url = ("https://api.search.brave.com/res/v1/web/search?count=3&extra_snippets=true&q="
       + urllib.parse.quote(QUERY))

req = urllib.request.Request(url, headers={
    "Accept": "application/json",
    "X-Subscription-Token": KEY,
})

try:
    with urllib.request.urlopen(req, timeout=30) as r:
        data = json.loads(r.read().decode())
    items = (data.get("web") or {}).get("results") or []
    print("HTTP", r.status, "| results:", len(items))
    for i, it in enumerate(items[:3], 1):
        print(i, it.get("title", "")[:70])
        print("   ", it.get("url", ""))
except Exception as e:
    print("ERR", type(e).__name__, e)
