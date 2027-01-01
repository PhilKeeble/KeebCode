"""Queue user messages and replay cancelled reasoning through the real TUI."""
import json
import os
from pathlib import Path
import tempfile
import termios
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

        with terminal(home, 120, rows=48) as (master, child, wait_for, _):
            server.started = threading.Event()
            server.release = threading.Event()
            server.hold_thinking = True
            server.script = [("first answer", 300, 10, 3, "stop", ["checking", " further"]),
                             ("queued answer", 400, 10, 3, "stop")]
            submit(master, "original task")
            assert server.started.wait(3)
            submit(master, "look at X")
            submit(master, "and check Y")
            waiting = wait_for(b"and check Y")
            assert b"Queued (2)    Up to edit" in waiting and b"Sent from queue" not in waiting
            assert b"38;2;241;196;117m  Queued" in waiting
            assert b"\033[41;1H" in waiting and b"\033[42;1H" in waiting
            assert len(server.requests) == 1, "Queue must not interrupt or request early"
            os.write(master, b"draft\033[D\033[A")
            editing = wait_for(b"Editing 2/2")
            assert b"and check Y" in editing and b"draft" in editing
            os.write(master, b"\033[A\177Z\r")
            wait_for(b"look at Z")
            os.write(master, b"!\033[A\001and check W\033[13;2uagain")
            wait_for(b"again")
            server.hold_thinking = False
            server.release.set()
            finished = wait_for(b"  Execute")
            assert b"checking further" in finished and b"first answer" in finished
            assert b"Esc send original" in finished and b"Sent from queue" not in finished
            assert len(server.requests) == 1, "Finishing the stream must wait for the edit"
            os.write(master, b"\r")
            sent = wait_for(b"queued answer")
            assert sent.count(b"You  /  Sent from queue") == 1
            assert b"draf!t" in sent, "Editing must restore the prompt and its cursor"
            assert server.requests[1]["messages"] == [
                {"role": "user", "content": "original task"},
                {"role": "assistant", "content": "first answer", "reasoning_content": "checking further"},
                {"role": "user", "content": "look at Z\n\nand check W\nagain"}]
            os.write(master, b"\001\177")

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
        assert [(e["index"], e["text"]) for e in log if e["type"] == "queue_edit"] == [
            (0, "look at Z"), (1, "and check W\nagain")]
        assert not any(e["type"] == "steer" for e in log)
        with terminal(home, 120, rows=100) as (master, child, wait_for, _):
            submit(master, "/history")
            wait_for(b"Project history")
            os.write(master, b"r")
            restored = wait_for(b"Session resumed")
            assert b"Up to edit" not in restored and b"and check Y" not in restored
            assert b"checking further" in restored and b"and check W" in restored
            assert restored.count(b"You  /  Sent from queue") == 2
            assert len(server.requests) == 7
            server.script = [("followed up", 1000, 10, 3, "stop")]
            submit(master, "follow up")
            wait_for(b"followed up")
            assert {"role": "assistant", "content": "",
                    "reasoning_content": "checking"} in server.requests[-1]["messages"]
            server.started = threading.Event()
            server.release = threading.Event()
            server.hold_thinking = True
            server.script = [("Window full", 32700, 10, 3, "stop")]
            submit(master, "fill window")
            assert server.started.wait(3)
            submit(master, "must stay queued")
            wait_for(b"must stay queued")
            submit(master, "delete this")
            wait_for(b"Queued (2)")
            os.write(master, b"\033[A\001\177")
            wait_for(b"Enter remove")
            os.write(master, b"\r")
            wait_for(b"Queued    Up to edit")
            # Local commands cannot be smuggled into a queued chat or run via editing.
            os.write(master, b"\033[A\001!exit\r")
            wait_for(b"clear the field")
            os.write(master, b"\033[27u")
            wait_for(b"must stay queued")
            os.write(master, b"\033[A\001revised for later\r")
            wait_for(b"revised for later")
            server.hold_thinking = False
            server.release.set()
            held = wait_for(b"Queued message held")
            assert b"Sent from queue" not in held and len(server.requests) == 9
            submit(master, "/quit")
            assert child.wait(timeout=3) == 0

        log = [json.loads(line) for line in path.read_bytes().splitlines()]
        assert [e["text"] for e in log if e["type"] == "queue_edit"][-2:] == ["", "revised for later"]
        assert "!exit" not in path.read_text()
        with terminal(home, 80) as (master, child, wait_for, _):
            submit(master, "/history")
            wait_for(b"Project history")
            os.write(master, b"\r")
            viewed = wait_for(b"revised for later")
            assert b"delete this" not in viewed and b"Up to edit" not in viewed
            os.write(master, b"r")
            wait_for(b"Up to edit")
            assert len(server.requests) == 9

            # Up must cross a hard break and a soft wrap before reaching the queue.
            os.write(master, b"a" * 76 + b"\033[13;2ub\033[A\033[A")
            draft = wait_for(b"\033[20;6H")
            assert b"Editing" not in draft
            os.write(master, b"\033OA")
            wait_for(b"Editing 1/1")
            termios.tcsetwinsize(master, (10, 40))
            narrow = wait_for(b"\033[4;22H")
            assert b"Editing queue" in narrow and b"revised for later" in narrow
            os.write(master, b"\033OB")
            wait_for(b"Queued")
            termios.tcsetwinsize(master, (24, 80))
            wait_for(b"\033[20;6H")
            os.write(master, b"\033[A\001discarded\033[27u")
            wait_for(b"\033[20;6H")
            assert len(server.requests) == 9, "Leaving an edit must not send a resumed queue"
            os.write(master, b"\001/quit\r")
            assert child.wait(timeout=3) == 0
