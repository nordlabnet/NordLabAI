"""Repair the mojibake that PowerShell's Set-Content introduced in settings.html."""

import io
import re

PATH = r"RFIX\settings.html"
s = io.open(PATH, encoding="utf-8").read()

# Any surviving mojibake sequence becomes plain ASCII: this page is English-only.
s = re.sub(r"NordLabAI\s*\u0432\u0402\u201d\s*Settings", "NordLab AI - Settings", s)
s = re.sub(r"placeholder=\"sk-\u0432\u0402\u00a6\"", 'placeholder="sk-..."', s)
s = re.sub(r"placeholder=\"BSA\u0432\u0402\u00a6\"", 'placeholder="BSA..."', s)
s = re.sub(r"status\('testing\u0432\u0402\u00a6', false\)", "status('testing...', false)", s)

io.open(PATH, "w", encoding="utf-8").write(s)

left = [m.start() for m in re.finditer("\u0432\u0402", s)]
print("remaining mojibake:", len(left))
