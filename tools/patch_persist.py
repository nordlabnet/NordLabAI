"""One-off patch: persist assistant and tool messages into the dialog file."""

import io

PATH = r"RFIX\app.html"
s = io.open(PATH, encoding="utf-8").read()

assistant_old = "      history.push({ role: 'assistant', content: msg.content || null, tool_calls: msg.tool_calls });"
assistant_new = assistant_old + (
    "\n      await persist({ role: 'assistant', content: msg.content || null, tool_calls: msg.tool_calls });"
)
assert assistant_old in s, "assistant push not found"
s = s.replace(assistant_old, assistant_new, 1)

tool_old = """        history.push({ role: 'tool', tool_call_id: call.id,
                       content: out.length > 20000 ? out.slice(0, 20000) + '…' : out });"""
tool_new = """        const stored = out.length > 20000 ? out.slice(0, 20000) + '…' : out;
        history.push({ role: 'tool', tool_call_id: call.id, content: stored });
        await persist({ role: 'tool', tool_call_id: call.id, content: stored });"""
assert tool_old in s, "tool push not found"
s = s.replace(tool_old, tool_new, 1)

io.open(PATH, "w", encoding="utf-8").write(s)
print("persistence wired:", s.count("await persist("), "calls")
