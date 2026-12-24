"""Queue user messages and replay cancelled reasoning through the real TUI."""
import json
import os
from pathlib import Path
import tempfile
import threading


def exercise_queue(server, terminal):
    with tempfile.TemporaryDirectory() as home:
        config = Path(home) / ".keebcode"
        (config / "config").mkdir(parents=True)
        (config / "config" / "models.toml").write_text(
            '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
            f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
            'context = 32768\nmax_tokens = 512\n')
        (config / "config" / "settings.toml").write_text(
            '[tools]\nenabled = ["list"]\n[prompts]\ncompaction = "summarize"\n')
        server.requests.clear()
        server.wire.clear()

        def submit(master, text):
            os.write(master, text.encode() + b"\r")

        with terminal(home, 120) as (master, child, wait_for, _):
            server.started = threading.Event()
            server.release = threading.Event()
            server.hold_thinking = True
            server.script = [("first answer", 300, 10, 3, "stop"),
                             ("queued answer", 400, 10, 3, "stop")]
            submit(master, "original task")
            assert server.started.wait(3)
            submit(master, "look at X")
            submit(master, "and check Y")
            wait_for(b"Message queued")
            assert len(server.requests) == 1, "Queue must not interrupt or request early"
            server.hold_thinking = False
            server.release.set()
            wait_for(b"queued answer")
            assert server.requests[1]["messages"] == [
                {"role": "user", "content": "original task"},
                {"role": "assistant", "content": "first answer", "reasoning_content": "checking"},
                {"role": "user", "content": "look at X\n\nand check Y"}]

            server.interrupt_on = "reasoning_content"
            server.script = [("unreachable", 500, 10, 3, "stop"),
                             ("corrected", 600, 10, 3, "stop")]
            submit(master, "cancel task")
            wait_for(b"checking")
            os.write(master, b"\033[27u")
            wait_for(b"Context retained.")
            submit(master, "no, look at the other file")
            wait_for(b"corrected")
            assert server.requests[-1]["messages"][-3:] == [
                {"role": "user", "content": "cancel task"},
                {"role": "assistant", "content": "", "reasoning_content": "checking"},
                {"role": "user", "content": "no, look at the other file"}]
            assert server.interrupts >= 1

            server.script = [([("list", {"path": "."})], 700, 10, 3, "tool_calls"),
                             ("tool finished", 800, 10, 3, "stop"),
                             ("later answer", 900, 10, 3, "stop")]
            submit(master, "tool task")
            wait_for(b"TOOL  list")
            submit(master, "later")
            wait_for(b"later answer")
            messages = server.requests[-1]["messages"]
            assert messages[-2:] == [
                {"role": "assistant", "content": "tool finished", "reasoning_content": "checking"},
                {"role": "user", "content": "later"}]
            assert messages[-4]["tool_calls"][0]["function"]["name"] == "list"
            assert messages[-3]["role"] == "tool"

            submit(master, "/quit")
            assert child.wait(timeout=3) == 0

        path, = (config / "history").glob("*.jsonl")
        log = [json.loads(line) for line in path.read_bytes().splitlines()]
        assert sum(e["type"] == "queued" for e in log) == 3
        assert not any(e["type"] == "steer" for e in log)
        with terminal(home, 120) as (master, child, wait_for, _):
            submit(master, "/history")
            wait_for(b"Project history")
            os.write(master, b"r")
            wait_for(b"Session resumed")
            assert len(server.requests) == 7
            server.script = [("followed up", 1000, 10, 3, "stop")]
            submit(master, "follow up")
            wait_for(b"followed up")
            assert {"role": "assistant", "content": "",
                    "reasoning_content": "checking"} in server.requests[-1]["messages"]
            submit(master, "/quit")
            assert child.wait(timeout=3) == 0
