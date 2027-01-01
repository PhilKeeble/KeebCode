"""Phase 4 against a disposable terminal, a real shell and the HTTP fixture."""
import json
import os
from pathlib import Path
import tempfile
import time


def events(path):
    return [json.loads(line) for line in path.read_bytes().splitlines()]


def exercise_history(server, terminal):
    with tempfile.TemporaryDirectory() as home:
        root = Path(home)
        config = root / ".keebcode"
        config.mkdir()
        (config / "config").mkdir()
        history = config / "history"
        work = root / "work"
        (work / "nested").mkdir(parents=True)
        (work / "nested/AGENTS.md").write_text("ignore nested instructions")
        (work / "SYSTEM.md").write_text("ignore workspace SYSTEM.md")
        personal = config / "config/SYSTEM.md"
        original_prompt = "  Personal prompt ☃  \r\nLast line\n"
        personal.write_bytes(original_prompt.encode())
        prompt_cost = (len(original_prompt.encode()) + 3) // 4 + 4
        agents = work / "AGENTS.md"
        original_rules = "Root instructions  \r\nLine two\n"
        system = {"role": "system", "content": original_rules}
        agents.write_bytes(original_rules.encode())
        skills = config / "skills"
        skills.mkdir()
        prefix = [{"role":"system","content":original_prompt}, system,
                  {"role":"system","content":"Bravo skill  \r\n"},
                  {"role":"system","content":"Alpha skill\n"}]
        for name, item in zip(["Bravo", "Alpha"], prefix[2:]):
            (skills / (name + ".md")).write_bytes(item["content"].encode())
        settings = config / "config" / "settings.toml"
        settings.write_text(
            '[history]\nenabled = true\nflush_interval_ms = 25\n'
            '[tools]\nenabled = ["read","shell","edit","web_search","web_fetch"]\n'
            '[compaction]\nkeep_recent_percent = 0\n[prompts]\ncompaction = "fixture summary"\n')
        (config / "config" / "models.toml").write_text(
            '[general]\nmodel = "test"\n'
            f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1/"\n'
            'model = "fixture"\nname = "Test model"\ncontext = 32768\nmax_tokens = 128\n'
            'thinking_levels = ["off", "low"]\nthinking_format = "chat_template_kwargs"\n')
        server.requests.clear()
        server.wire.clear()
        server.script = [
            ([("shell", {"command": "echo original > file; echo out; echo bad > ../.keebcode/history/bad"}),
              ("edit", {"path": "file", "old": "original", "new": "workspace"})],
             200, 10, 3, "stop"),
            ("first answer", 500, 10, 3, "stop"),
            ([("read", {"path": "file"})], 650, 10, 3, "stop"),
            ("recent answer", 720, 10, 3, "stop"),
            ("hand off", 500, 10, 3, "stop"),
            ("unfinished text", 780, 20, 3, "length"),
        ]

        def submit(line):
            os.write(master, line.encode() + b"\r")

        def quit_session():
            submit("/quit")
            assert child.wait(timeout=3) == 0

        with terminal(home, 145) as (master, child, wait_for, startup):
            assert f"Loaded SYSTEM.md as system (~{prompt_cost} tokens)".encode() in startup
            assert b"Loaded AGENTS.md as system (~12 tokens)" in startup
            assert b"Tools Loaded - [read], [shell], [edit], [web_search], [web_fetch]" in startup
            assert b"Skills Loaded - none" in startup
            assert f"Context ~{prompt_cost + 12}/32768".encode() in startup
            agents.write_text("Replacement rules")
            personal.write_text("Replacement prompt")
            os.write(master, b"\033OQ")
            initial = wait_for(b"Root instructions")
            assert initial.index(b"Personal prompt") < initial.index(b"Root instructions")
            os.write(master, b"\033[27u")
            wait_for(b"Loaded AGENTS.md")
            submit("/context")
            wait_for(f"SYSTEM.md ~{prompt_cost} tokens. AGENTS.md ~12 tokens.".encode())
            submit("!echo only-local")
            wait_for(b"OK shell exit=0")
            assert not history.exists()
            submit("/skill")
            wait_for(b"Enter toggle")
            os.write(master, b"\r")
            wait_for(b"[Alpha]")
            os.write(master, b"\x7f/skill\r\033[B\r")
            wait_for(b"[Bravo]")
            os.write(master, b"/skill\r\r")
            wait_for(b"[Bravo] [Alpha]")
            os.write(master, b"\033OQ")
            wait_for(b"Bravo skill")
            os.write(master, b"\033[27u")
            (skills / "Bravo.md").unlink()
            (skills / "Alpha.md").write_text("Changed on disk")
            submit("original secret=123")
            wait_for(b"Y approve")
            os.write(master, b"y\r")
            output = wait_for(b"Context 507/32768")
            assert b"1 + workspace" in output and b"Permission denied" not in output, output
            original, = history.glob("*.jsonl")
            assert original.name.startswith("work-"), original.name
            assert (history / "bad").read_text() == "bad\n"
            before = original.read_bytes()
            submit(f"!echo private-only > {history / 'local-note'}; echo visible > local")
            wait_for(b"LOCAL  OK shell")
            assert original.read_bytes() == before
            assert (history / "local-note").read_text() == "private-only\n"
            assert (root / "work/local").read_text() == "visible\n"
            submit("/reload")
            wait_for(b"Reloaded configuration")
            submit("/mark evaluate this")
            wait_for(b"evaluate this")
            os.write(master, b"\t")
            wait_for(b"Thinking off")
            submit("follow up")
            wait_for(b"Context 727/32768")
            submit("/compact")
            wait_for(b"A accept")
            os.write(master, b"a")
            wait_for(b"Compaction applied")
            submit("/web")
            wait_for(b"Web tools disabled")
            os.write(master, b"\033[Z")
            wait_for(b"Plan mode")
            submit("unfinished question")
            wait_for(b"Context retained.")
            submit("/new")
            fresh = wait_for(b"Sent 0   Received 0   Context ~18/32768")
            assert b"Loaded SYSTEM.md" in fresh and b"Loaded AGENTS.md" in fresh
            saved_wire = server.wire.copy()
            task = {"role": "user", "content": "original secret=123"}
            follow = {"role": "user", "content": "follow up"}
            assert server.requests[0]["messages"] == prefix + [task]
            for i, request in enumerate(server.requests):
                messages = request["messages"]
                assert [m for m in messages if m["role"] == "system"] == prefix
                assert messages[:len(prefix)+1] == prefix + [task]
                assert messages.count(follow) == int(i >= 2)
            assert server.requests[4]["messages"][-1]["content"] == "fixture summary"
            assert "tools" not in server.requests[4]
            assert [t["function"]["name"] for t in server.requests[5]["tools"]] == ["read"]
            assert server.requests[5]["messages"] == prefix + [task, follow,
                {"role": "assistant", "content": "hand off"}, {"role": "user", "content": "unfinished question"}]
            submit("/mark separate session")
            wait_for(b"separate session")
            quit_session()
        assert len(list(history.glob("*.jsonl"))) == 2
        first = original.read_bytes()
        assert b"private-only" not in first and b"only-local" not in first
        assert first.count(b"original secret=123") == 1
        assert first.count(b"+++ b/file") == 1 and b"--- a/file" in first
        assert first.count(b"Root instructions") == 1 and b"Replacement rules" not in first
        assert first.count(b"Personal prompt") == 1 and b"Replacement prompt" not in first
        assert events(original)[0]["state"]["system_md"] == original_prompt
        assert events(max(history.glob("*.jsonl")))[0]["state"]["system_md"] == "Replacement prompt"
        assert events(max(history.glob("*.jsonl")))[0]["state"]["agents_md"] == "Replacement rules"
        agents.unlink()
        personal.unlink()
        log = events(original)
        assert log[0]["state"]["web"] is True
        assert [e["state"]["web"] for e in log if e["type"] == "state"][-1] is False
        kinds = [e["type"] for e in log]
        for kind in ("session_start", "mark", "thinking", "output", "diff", "tool_batch",
                     "tool_call", "tool_result", "preview", "accept", "error", "turn_end", "session_end"):
            assert kind in kinds, kind
        assert log[-1]["completed"] == 2 and log[-1]["totals"]["sent"] == 3350
        assert [e["success"] for e in log if e["type"] == "tool_result"] == [True, True, True]
        ends = [e for e in log if e["type"] == "request_end"]
        assert ends[-1]["finish_reason"] == "length" and len(ends) == len(saved_wire) == 6
        assert all(e["first_token_ms"] >= 0 and e["reasoning_tokens"] == 3 for e in ends)
        assert all("messages" not in e for e in log)
        assert not any(b"evaluate this" in req for req in saved_wire)

        # Change current schemas. Each historical F2 body must still match the original wire.
        settings.write_text(settings.read_text().replace('"read","shell","edit"', '"read","edit"'))
        # Keep both instruction notices, /context and the first file diff in view.
        with terminal(home, 3500, rows=40) as (master, child, wait_for, _):
            submit("/history")
            wait_for(b"Project history")
            os.write(master, b"\033[B\r")
            wait_for(b"Request 6/6")
            os.write(master, b"\033[5~" * 10)
            replayed = wait_for(b"1 + workspace")
            assert b"Edited file  file" in replayed and b"48;2;14;31;26m  out" in replayed
            os.write(master, b"\033OQ")
            for index in reversed(range(6)):
                wait_for(saved_wire[index])
                if index:
                    os.write(master, b"\033[D")
            os.write(master, b"\033[27u")
            wait_for(b"R resume")
            assert original.read_bytes() == first
            os.write(master, b"r")
            resumed = wait_for(b"Sent 3350")
            assert b"Session resumed" in resumed and b"Plan" in resumed
            assert len(server.wire) == 6
            server.script = [("continued", 600, 10, 3, "stop")]
            submit("continue here")
            wait_for(b"Context 607/32768")
            sent = server.requests[-1]
            assert sent["messages"][:len(prefix)+2] == prefix + [task, follow]
            assert sent["chat_template_kwargs"]["reasoning_effort"] == "off"
            assert [t["function"]["name"] for t in sent["tools"]] == ["read"]
            assert sent["messages"] == server.requests[-2]["messages"] + [
                {"role": "assistant", "content": "", "reasoning_content": "checking"},
                {"role": "user", "content": "continue here"}]
            assert b"hand off" in server.wire[-1] and b"follow up" in server.wire[-1]
            assert b"unfinished text" not in server.wire[-1] and b"evaluate this" not in server.wire[-1]
            os.write(master, b"\033[Z")
            wait_for(b"Execute mode")
            server.script = [
                ([("edit", {"path": "file", "old": "workspace", "new": "changed"})], 650, 10, 3, "stop"),
                ("updated", 720, 10, 3, "stop")]
            submit("edit after resume")
            wait_for(b"Context 727/32768")
            assert "OK updated" in server.requests[-1]["messages"][-1]["content"]
            assert (work / "file").read_text() == "changed\n"
            quit_session()
        assert original.read_bytes().startswith(first)
        log = events(original)
        assert [e["id"] for e in log] == list(range(1, len(log)+1))
        assert [e["type"] for e in log].count("session_resume") == 1
        assert log[-1]["completed"] == 4 and len(list(history.glob("*.jsonl"))) == 2

        # An abrupt stop retains the submitted prompt and exposed reasoning.
        with terminal(home, 120) as (master, child, wait_for, _):
            existing = set(history.glob("*.jsonl"))
            server.started.clear()
            server.hold_thinking = True
            server.release.clear()
            submit("power loss")
            assert server.started.wait(3)
            wait_for(b"checking")
            interrupted, = set(history.glob("*.jsonl")) - existing
            deadline = time.monotonic()+2
            while b'"type":"thinking"' not in interrupted.read_bytes() and time.monotonic() < deadline:
                time.sleep(0.03)
            partial = events(interrupted)
            assert partial[-1]["type"] == "thinking", [event["type"] for event in partial]
            assert "system_md" not in partial[0]["state"]
            child.kill()
            child.wait()
            server.disconnected = True
            server.hold_thinking = False
            server.release.set()
        # A prompt added later must not leak into a session saved without one.
        personal.write_text("For new sessions only")
        with terminal(home, 120) as (master, child, wait_for, _):
            submit("/history")
            wait_for(b"Project history")
            os.write(master, b"r")
            wait_for(b"Session resumed")
            submit("fresh")
            wait_for(b"Context 71/32768")
            assert server.requests[-1]["messages"] == [
                {"role": "user", "content": "power loss"},
                {"role": "assistant", "content": "", "reasoning_content": "checking"},
                {"role": "user", "content": "fresh"}]
            quit_session()
        personal.unlink()
        # A second TUI may inspect the live log but cannot append while another owns it.
        with terminal(home, 120) as (master, child, wait_for, _):
            submit("/mark still open")
            wait_for(b"still open")
            live = max(history.glob("*.jsonl"))
            before = live.read_bytes()
            with terminal(home, 120) as (other, viewer, wait_other, _):
                os.write(other, b"/history\r")
                wait_other(b"Project history")
                os.write(other, b"r")
                wait_other(b"Session already open")
                assert live.read_bytes() == before
                os.write(other, b"\033[27u\033[27u/quit\r")
                assert viewer.wait(timeout=3) == 0
            quit_session()

        # Only explicit resume repairs a torn final record. Preserve raw bytes
        # even across another crash and never overwrite a previous backup.
        count = len(server.requests)
        first = Path(str(live) + ".partial")
        second = Path(str(live) + ".1.partial")
        for backup, fragment in [(first, b'{"type":"incomplete'), (second, b'{"text":"\xf0\x9f')]:
            intact = live.read_bytes()
            live.write_bytes(intact + fragment)
            with terminal(home, 150) as (master, child, wait_for, _):
                submit("/history")
                wait_for(b"Project history")
                os.write(master, b"\r")
                assert b"still open" in wait_for(b"Resume will save the fragment")
                assert live.read_bytes() == intact + fragment and not backup.exists()
                os.write(master, b"r")
                wait_for(b"Fragment saved to")
                quit_session()
            assert live.read_bytes().startswith(intact)
            assert backup.read_bytes() == fragment and first.read_bytes() == b'{"type":"incomplete'
            assert all(e["id"] == i for i, e in enumerate(events(live), 1))

        # A valid final record only needs its newline restored.
        intact = live.read_bytes()
        live.write_bytes(intact[:-1])
        with terminal(home, 150) as (master, child, wait_for, _):
            submit("/history")
            wait_for(b"Project history")
            os.write(master, b"r")
            wait_for(b"Session resumed.")
            quit_session()
        assert live.read_bytes().startswith(intact)
        assert all(e["id"] == i for i, e in enumerate(events(live), 1))
        assert set(history.glob("*.partial")) == {first, second}
        assert len(server.requests) == count

        settings.write_text(settings.read_text().replace("enabled = true", "enabled = false"))
        files = set(history.glob("*"))
        with terminal(home, 120) as (master, child, wait_for, _):
            submit("without logs")
            wait_for(b"Context 71/32768")
            submit("/history")
            wait_for(b"History disabled")
            quit_session()
        assert files == set(history.glob("*"))

        # A large prefix is never trimmed to make the first request fit.
        agents.write_bytes(b"x" * (32768 * 4))
        personal.write_bytes(b"")
        count = len(server.requests)
        with terminal(home, 145) as (master, child, wait_for, startup):
            assert b"Context ~32772/32768" in startup
            submit("draft")
            wait_for(b"Full AGENTS.md")
            os.write(master, b"\177" * len("draft"))
            agents.write_bytes(b"\xff")
            submit("/new")
            wait_for(b"Cannot load workspace AGENTS.md")
            agents.write_bytes(b"")
            submit("")
            wait_for(b"Context 0/32768")
            assert len(server.requests) == count
            submit("fresh")
            wait_for(b"Context 71/32768")
            assert server.requests[-1]["messages"] == [{"role": "user", "content": "fresh"}]
            quit_session()

        personal.write_bytes(b"p" * (32768 * 4))
        count = len(server.requests)
        with terminal(home, 145) as (master, child, wait_for, startup):
            assert b"Context ~32772/32768" in startup
            submit("draft")
            wait_for(b"Full SYSTEM.md")
            personal.write_bytes(b"\xff")
            submit("\001/new")
            wait_for(b"Cannot load config/SYSTEM.md")
            submit("\001still blocked")
            wait_for(b"Full SYSTEM.md")
            assert len(server.requests) == count
            personal.write_bytes(b"only personal\n")
            submit("\001/new")
            wait_for(b"Loaded SYSTEM.md")
            submit("fresh")
            wait_for(b"Context 71/32768")
            assert server.requests[-1]["messages"] == [
                {"role":"system","content":"only personal\n"}, {"role":"user","content":"fresh"}]
            quit_session()
