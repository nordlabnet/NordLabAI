"""Offline check: does the base64 bridge protocol round-trip a Cyrillic payload exactly?

Mirrors the JS encoder (toBase64) and the C++ GetJsonString + Base64Decode path.
"""

import base64
import json

body = json.dumps(
    {
        "model": "deepseek-chat",
        "messages": [
            {"role": "system", "content": "Ты помощник «NordLab» — отвечай по-русски."},
            {"role": "user", "content": 'удали размеры, которые я выделил "тут" \\ и слэшем'},
        ],
        "stream": False,
    },
    ensure_ascii=False,
)

b64 = base64.b64encode(body.encode("utf-8")).decode()
payload = json.dumps({"id": "chatStart:1:1700000000", "bodyB64": b64})


def get_json_string(js, key):
    """Same algorithm as nordlab::GetJsonString."""
    needle = '"%s"' % key
    pos = js.find(needle)
    if pos < 0:
        return ""
    pos = js.find(":", pos + len(needle))
    pos = js.find('"', pos + 1)
    out = []
    i = pos + 1
    mapping = {"n": "\n", "r": "\r", "t": "\t", '"': '"', "\\": "\\", "/": "/"}
    while i < len(js):
        c = js[i]
        if c == "\\" and i + 1 < len(js):
            nxt = js[i + 1]
            out.append(mapping.get(nxt, nxt))
            i += 2
            continue
        if c == '"':
            break
        out.append(c)
        i += 1
    return "".join(out)


extracted = get_json_string(payload, "bodyB64")
decoded = base64.b64decode(extracted).decode("utf-8")

print("payload length:", len(payload))
print("extracted b64 ok:", extracted == b64)
print("round-trip exact:", decoded == body)
print("sample:", decoded[:100].encode("ascii", "replace").decode())
