"""Fix the language <option> labels that were double-encoded (Español / Русский)."""

import io
import re

PATH = r"RFIX\settings.html"
s = io.open(PATH, encoding="utf-8").read()

# Replace whatever text sits inside these options, regardless of how it got mangled.
s = re.sub(r'(<option value="es">)(.*?)(</option>)', r"\1Español\3", s)
s = re.sub(r'(<option value="ru">)(.*?)(</option>)', r"\1Русский\3", s)
s = re.sub(r'(<option value="de">)(.*?)(</option>)', r"\1Deutsch\3", s)
s = re.sub(r'(<option value="en">)(.*?)(</option>)', r"\1English\3", s)

io.open(PATH, "w", encoding="utf-8").write(s)

for line in s.splitlines():
    if "<option value=" in line:
        print(line.strip())
