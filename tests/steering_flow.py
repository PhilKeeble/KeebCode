"""Interrupt live streams and redirect a running batch through the real TUI."""
import json
import os
from pathlib import Path
import tempfile


def exercise_steering(server, terminal):
    with tempfile.TemporaryDirectory() as home:
        config = Path(home) / ".keebcode"
        config.mkdir()
        (config / "config").mkdir()
        (config / "config" / "models.toml").write_text(
            '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
            f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
            'context = 32768\nmax_tokens = 512\n')
        (config / "config" / "settings.toml").write_text(
            '[tools]\nenabled = ["shell"]\n[prompts]\ncompaction = "summarize"\n')
        server.requests.clear()
        server.wire.clear()

        def user(text):
            return {"role": "user", "content": text}

        def submit(text):
            os.write(master, text.encode() + b"\r")

        with terminal(home, 150) as (master, child, wait_for, _):
            server.interrupt_on = "reasoning_content"
            server.script = [("unreachable", 300, 10, 2, "stop"), ("updated", 400, 10, 3, "stop")]
            submit("original task")
            wait_for(b"checking")
            submit("change course")
            wait_for(b"Context 407/32768")
            assert server.interrupts == 1
            expected = [user("original task"), user("change course")]
            assert server.requests[1]["messages"] == expected
            expected.append({"role": "assistant", "content": "updated", "reasoning_content": "checking"})

            server.interrupt_on = "content"
            server.script = [("unfinished answer", 500, 10, 2, "stop"),
                             ([("shell", {"command": "sleep 0.45; echo first >> order; echo first"}),
                               ("shell", {"command": "echo second >> order; echo second"})],
                              600, 40, 2, "stop"),
                             ("done", 800, 10, 3, "stop")]
            submit("another task")
            wait_for(b"unfinished answer")
            os.write(master, b"\033[200~use this\ninstead\033[201~\r")
            wait_for(b"TOOL  shell")
            assert server.interrupts == 2
            expected.extend([user("another task"), user("use this\ninstead")])
            assert server.requests[3]["messages"] == expected
            submit("after both")
            wait_for(b"Steering after batch")
            submit("one more change")
            wait_for(b"Context 807/32768")
            assert (Path(home) / "work/order").read_text() == "first\nsecond\n"
            messages = server.requests[4]["messages"]
            assert messages[:-5] == expected
            calls = messages[-5]["tool_calls"]
            assert len(calls) == 2
            for i, word in enumerate(["first", "second"]):
                result = messages[-4+i]
                assert result["role"] == "tool" and result["tool_call_id"] == calls[i]["id"]
                assert result["content"].endswith(word + "\n")
            assert messages[-2:] == [user("after both"), user("one more change")]

            server.interrupt_on = "tool_calls"
            server.script = [([("shell", {"command": "touch unexpected"})], 830, 10, 3, "stop"),
                             ("revised", 900, 10, 3, "stop")]
            submit("last task")
            wait_for(b"Preparing tool")
            submit("redirect")
            wait_for(b"Context 907/32768")
            assert server.interrupts == 3 and not (Path(home) / "work/unexpected").exists()
            final = messages + [{"role": "assistant", "content": "done",
                                 "reasoning_content": "checking"}, user("last task"), user("redirect")]
            assert server.requests[-1]["messages"] == final and len(server.requests) == 7
            submit("/quit")
            assert child.wait(timeout=3) == 0

        path, = (config / "history").glob("*.jsonl")
        log = [json.loads(line) for line in path.read_bytes().splitlines()]
        assert sum(e["type"] == "steer" for e in log) == 5
        assert sum(e.get("outcome") == "steered" for e in log) == 3
        assert log[-1]["completed"] == 3
        assert any(e.get("text") == "unfinished answer" for e in log)
        with terminal(home, 3500) as (master, child, wait_for, _):
            submit("/history")
            wait_for(b"Project history")
            submit("")
            wait_for(b"Request 7/7")
            os.write(master, b"\033OQ")
            for i in reversed(range(7)):
                wait_for(server.wire[i])
                if i:
                    os.write(master, b"\033[D")
            os.write(master, b"\033[27u")
            wait_for(b"R resume")
            os.write(master, b"r")
            wait_for(b"Session resumed")
            assert len(server.requests) == 7
            server.script = [("continued", 980, 10, 3, "stop")]
            submit("follow up")
            wait_for(b"Context 987/32768")
            assert server.requests[-1]["messages"] == final + [
                {"role": "assistant", "content": "revised", "reasoning_content": "checking"},
                user("follow up")]

            # Esc while a batch drains must suppress the pending restart.
            server.script = [([("shell", {"command": "sleep 5"})], 1100, 10, 3, "stop")]
            submit("cancel during batch")
            wait_for(b"TOOL  shell  sleep 5")
            submit("do not send after escape")
            wait_for(b"Steering after batch")
            os.write(master, b"\033[27u")
            wait_for(b"Context retained.")
            server.script = [("fresh", 1200, 10, 3, "stop")]
            submit("fresh prompt")
            wait_for(b"Context 1207/32768")
            assert len(server.requests) == 10
            tail = server.requests[-1]["messages"][-5:]
            assert tail[0] == user("cancel during batch")
            assert tail[1]["tool_calls"][0]["function"]["name"] == "shell"
            assert tail[2]["role"] == "tool" and "Cancelled" in tail[2]["content"]
            assert tail[-2:] == [user("do not send after escape"), user("fresh prompt")]
            submit("/quit")
            assert child.wait(timeout=3) == 0
