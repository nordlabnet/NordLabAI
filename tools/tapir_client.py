"""Minimal JSON client for the Tapir commands of the embedded engine (no dependencies).

The engine compiled into NordLabAI registers them as NordLabCommand.*; set
NORDLAB_NAMESPACE=TapirCommand to talk to a separately installed Tapir add-on.
"""
import json
import os
import time
import urllib.error
import urllib.request

PORT = 19723
NAMESPACE = os.environ.get("NORDLAB_NAMESPACE", "NordLabCommand")
URL = f"http://127.0.0.1:{PORT}"


class TapirError(RuntimeError):
    pass


def run(command, parameters=None, timeout=120):
    """Run one Tapir command, return the addOnCommandResponse dict."""
    body = {
        "command": "API.ExecuteAddOnCommand",
        "parameters": {
            "addOnCommandId": {
                "commandNamespace": NAMESPACE,
                "commandName": command,
            },
            "addOnCommandParameters": parameters or {},
        },
    }
    req = urllib.request.Request(
        URL,
        data=json.dumps(body).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            payload = json.load(resp)
    except urllib.error.HTTPError as exc:
        raw = exc.read().decode("utf-8", "replace")
        raise TapirError(f"HTTP {exc.code}: {raw[:500]}") from None
    except Exception as exc:  # connection refused etc.
        raise TapirError(f"{type(exc).__name__}: {exc}") from None

    if "error" in payload:
        err = payload["error"]
        code = err.get("code")
        msg = err.get("message")
        raise TapirError(f"{code}: {msg}")
    result = payload.get("result", {})
    resp = result.get("addOnCommandResponse", result)
    return resp


if __name__ == "__main__":
    t0 = time.time()
    print(json.dumps(run("GetAddOnVersion"), indent=2))
    print(f"({time.time() - t0:.2f}s)")
