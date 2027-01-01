"""Check the skill catalog, read_skill and their history replay."""
import json
import os
from pathlib import Path


def exercise_skills(server, home, terminal):
    root = Path(home) / "skills"
    config = root / ".keebcode" / "config"
    config.mkdir(parents=True)
    (root / ".keebcode" / "skills").mkdir(parents=True)
    (config / "models.toml").write_text(
        '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
        f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
        'context = 65536\nmax_tokens = 128\n')
    (config / "settings.toml").write_text(
        '[tools]\nenabled = ["read","read_skill","shell"]\nmax_result_bytes = 512\n'
        '[history]\nenabled = true\nflush_interval_ms = 1\n'
        '[prompts]\ncompaction = "fixture summary"\n')
    alpha = "---\r\nname: alpha\r\ndescription: First skill.\r\n---\r\n" + "details\r\n" * 15000 + "end \u2603"
    beta = "---\nname: beta\ndescription: Second skill.\n---\nBeta body\n"
    (root / ".keebcode" / "skills" / "alpha.md").write_text(alpha)
    (root / ".keebcode" / "skills" / "beta.md").write_text(beta)
    (root / ".keebcode" / "skills" / "plain.md").write_text("No frontmatter.\n")
    catalog = ("Available skills:\n- alpha: First skill.\n- beta: Second skill.\n"
               "Use read_skill with the exact name when a listed skill is relevant to the task.")
    server.requests.clear()
    server.wire.clear()
    server.script = [
        ([("read_skill", {"name": "alpha"})], 90, 5, 2, "tool_calls"),
        ("Used alpha.", 34000, 5, 2, "stop"),
        ([("read_skill", {"name": "nope"})], 34100, 5, 2, "tool_calls"),
        ("Used fallback.", 34200, 5, 2, "stop"),
        ("summary candidate", 34300, 10, 3, "stop"),
        ("after summary", 600, 10, 3, "stop"),
    ]
    with terminal(str(root), 100, rows=24) as (master, child, wait_for, startup):
        assert b"Tools Loaded - [read], [read_skill], [shell]" in startup
        assert b"Skills Loaded - [alpha], [beta]" in startup
        def submit(text):
            os.write(master, text.encode() + b"\r")

        submit("Use a skill")
        wait_for(b"Used alpha.")
        assert server.requests[0]["messages"] == [
            {"role": "system", "content": catalog},
            {"role": "user", "content": "Use a skill"}]
        assert [t["function"]["name"] for t in server.requests[0]["tools"]] == ["read", "read_skill", "shell"]
        assert server.requests[0]["tools"][1] == {"type":"function", "function":{
            "name":"read_skill",
            "description":"Read the full text of an available skill by its exact name. Use it when a listed skill is relevant to the task.",
            "parameters":{"type":"object", "properties":{"name":{"type":"string"}}, "required":["name"]}}}
        first = server.requests[0]
        assert server.requests[1] == {**first, "messages": first["messages"] + [
            {"role":"assistant", "content":"", "reasoning_content":"checking",
             "tool_calls":[{"id":"call_0","type":"function",
                            "function":{"name":"read_skill","arguments":json.dumps({"name":"alpha"})}}]},
            {"role":"tool","tool_call_id":"call_0","content":alpha}]}
        submit("Use a missing skill")
        wait_for(b"Used fallback.")
        assert "Unknown skill 'nope'" in server.requests[3]["messages"][-1]["content"]
        submit("/compact")
        wait_for(b"A accept")
        submit("/approve off")
        wait_for(b"Shell auto")
        assert len(server.requests) == 5 and "tools" not in server.requests[4]
        os.write(master, b"a")
        wait_for(b"Compaction applied")
        assert all(catalog not in m.get("content", "") for m in server.requests[4]["messages"])
        submit("Continue")
        wait_for(b"after summary")
        assert server.requests[-1]["messages"][0] == {"role": "system", "content": catalog}
        submit("/quit")
        assert child.wait(timeout=3) == 0
    # History F2 reconstructs the original catalog request byte for byte.
    wire = server.wire[0]
    (root / ".keebcode" / "skills" / "alpha.md").write_text(alpha.replace("First skill.", "Changed."))
    with terminal(str(root), 3500, rows=32) as (master, child, wait_for, _):
        def submit(text):
            os.write(master, text.encode() + b"\r")

        submit("/history")
        wait_for(b"Project history")
        os.write(master, b"\r")
        wait_for(b"Request 6/6")
        for _ in range(5):
            os.write(master, b"\033[D")
        os.write(master, b"\033OQ")
        wait_for(wire)
        os.write(master, b"\033[27u")
        wait_for(b"R resume")
        os.write(master, b"r")
        wait_for(b"Session resumed")
        assert len(server.requests) == 6
        server.script = [("Next answer", 700, 10, 3, "stop")]
        submit("Continue again")
        wait_for(b"Next answer")
        assert server.requests[-1]["messages"][0] == {
            "role":"system", "content":catalog.replace("First skill.", "Changed.")}
        submit("/quit")
        assert child.wait(timeout=3) == 0
    exercise_catalog_budget(server, home, terminal)


def exercise_catalog_budget(server, home, terminal):
    def cost(value):
        return (len(value.encode()) + 3) // 4 + 4

    def tool_cost(request):
        schema = json.dumps(request["tools"], separators=(",",":"))
        return cost(schema) + cost(request["messages"][1]["content"])

    def setup(name, automatic=False):
        root = Path(home) / name
        config = root / ".keebcode/config"
        config.mkdir(parents=True)
        (root / ".keebcode/skills").mkdir()
        (config / "models.toml").write_text(
            '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
            f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
            'context = 2000\nmax_tokens = 128\n')
        (config / "settings.toml").write_text(
            '[tools]\nenabled = ["read_skill"]\nmax_result_bytes = 512\n'
            f'[compaction]\nautomatic = {str(automatic).lower()}\npreview_autocompact = false\n'
            '[prompts]\ncompaction = "handoff"\n')
        server.requests.clear()
        return root, root / ".keebcode/skills/test.md"

    root, skill = setup("catalog_edits")
    small = "---\nname: test\ndescription: small\n---\ntext"
    large = small.replace("small", "x" * 7600)
    skill.write_text(small)
    server.script = [("Before edit", 200, 4, 2, "stop"), ("After edit", 250, 4, 2, "stop")]
    with terminal(str(root), 140) as (master, child, wait, _):
        os.write(master, b"start\r")
        wait(b"Before edit")
        skill.write_text(large)
        os.write(master, b"/reload\rblocked\r")
        wait(b"Estimated input plus output exceeds")
        assert len(server.requests) == 1
        skill.write_text(small)
        os.write(master, b"\001/reload\rok\r")
        wait(b"After edit")
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
    skill.write_text(large)
    with terminal(str(root), 140) as (master, child, wait, _):
        os.write(master, b"/history\r")
        wait(b"Project history")
        os.write(master, b"r")
        wait(b"Session resumed")
        os.write(master, b"blocked\r")
        wait(b"Estimated input plus output exceeds")
        assert len(server.requests) == 2
        (root / ".keebcode/config/settings.toml").write_text('[tools]\nenabled = []\n')
        server.script = [("Text only", 100, 4, 2, "stop")]
        os.write(master, b"\001/reload\rno tools\r")
        wait(b"Text only")
        assert "tools" not in server.requests[-1]
        assert all(m["role"] != "system" for m in server.requests[-1]["messages"])

    # No provider prompt measurement is available for this interrupted stream.
    root, skill = setup("retry_catalog")
    personal = {"role": "system", "content": "Persistent prompt\n"}
    (root / ".keebcode/config/SYSTEM.md").write_text(personal["content"])
    skill.write_text(small)
    server.interrupt_on = "content"
    pieces = ["I will inspect the result. ", "I'm " * 16, "I'm " * 8, "I'm " * 8]
    server.script = [("unreachable", 300, 120, 120, "stop", pieces),
                     ("Recovered", -1, 10, 3, "stop")]
    with terminal(str(root), 140) as (master, child, wait, _):
        os.write(master, b"retry task\r")
        wait(b"Recovered")
        assert len(server.requests) == 2 and server.requests[0] == server.requests[1]
        assert server.requests[1]["messages"][0] == personal
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
    log, = (root / ".keebcode/history").glob("*.jsonl")
    events = [json.loads(line) for line in log.read_bytes().splitlines()]
    last = [e for e in events if e["type"] == "request_end"][-1]
    assert last["sent"] == cost(personal["content"]) + cost("retry task") + tool_cost(server.requests[1])

    # The file exceeds the per-result cap and the space left in the old context.
    # A complete retained exchange fits after compaction only with the short catalog.
    for fits in (True, False):
        root, skill = setup("checkpoint_" + str(fits), True)
        (root / ".keebcode/config/SYSTEM.md").write_text(personal["content"])
        body = small + "z" * 4000
        if not fits:
            # A long sibling description changes only the catalog, never the result.
            skill.with_name("other.md").write_text(
                "---\nname: other\ndescription: " + "y" * 3100 + "\n---\n")
        skill.write_text(body)
        server.script = [("Prior result", 1050, 10, 3, "stop"),
                         ([("read_skill", {"name":"test"})], 1650, 10, 3, "tool_calls")]
        if fits:
            server.script += [("short summary", 1660, 10, 3, "stop"),
                              ("Resumed result", -1, 10, 3, "stop")]
        with terminal(str(root), 140) as (master, child, wait, _):
            os.write(master, b"prior\r")
            wait(b"Prior result")
            os.write(master, b"read it\r")
            if fits:
                wait(b"Resumed result")
                assert len(server.requests) == 4
                summary, resumed = server.requests[2:]
                assert "tools" not in summary
                assert summary["messages"][0] == personal
                assert [m["role"] for m in summary["messages"]] == ["system","user","assistant","user","user"]
                assert resumed["messages"][:2] == server.requests[0]["messages"][:2]
                assert resumed["messages"][0] == personal and resumed["messages"].count(personal) == 1
                assert resumed["messages"][-1] == {"role":"tool","tool_call_id":"call_0","content":body}
            else:
                wait(b"Tool work paused.")
                assert len(server.requests) == 2
            os.write(master, b"/quit\r")
            assert child.wait(timeout=3) == 0
        log, = (root / ".keebcode/history").glob("*.jsonl")
        events = [json.loads(line) for line in log.read_bytes().splitlines()]
        assert [e["text"] for e in events if e["type"] == "tool_result"] == [body]
        if fits:
            baseline = next(e["totals"]["context"] for e in events if e["type"] == "accept")
            last = [e for e in events if e["type"] == "request_end"][-1]
            assert last["sent_estimated"]
            assert last["sent"] == baseline + tool_cost(resumed)
